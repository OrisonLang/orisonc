#include "orison/link/host_linker.hpp"
#include "orison/lowering/llvm_object_emitter.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

auto normalize_generated_symbols_for_shape_assertions(std::string output) -> std::string {
    constexpr auto marker = std::string_view {"__orison_owned_cleanup."};
    auto offset = std::size_t {0};
    while ((offset = output.find(marker, offset)) != std::string::npos) {
        auto const type_end = output.find('.', offset + marker.size());
        auto const symbol_end = output.find_first_of(" (\n\r\t", offset + marker.size());
        if (type_end != std::string::npos && symbol_end != std::string::npos && type_end < symbol_end) {
            output.erase(type_end, symbol_end - type_end);
            offset = type_end;
        } else {
            offset += marker.size();
        }
    }

    constexpr auto package_marker = std::string_view {"; package "};
    auto const package_start = output.find(package_marker);
    auto const package_end = output.find('\n', package_start);
    if (package_start != std::string::npos && package_end != std::string::npos) {
        auto const package_name = output.substr(
            package_start + package_marker.size(),
            package_end - package_start - package_marker.size()
        );
        auto const method_prefix = "__orison_method." + package_name + ".";
        offset = 0;
        while ((offset = output.find(method_prefix, offset)) != std::string::npos) {
            auto const symbol_end = output.find_first_of(" (\n\r\t", offset + method_prefix.size());
            auto const specialization = output.find("__", offset + method_prefix.size());
            if (symbol_end != std::string::npos && specialization != std::string::npos && specialization < symbol_end) {
                output.replace(offset, method_prefix.size(), "method.");
                offset += std::string_view {"method."}.size();
            } else {
                offset += method_prefix.size();
            }
        }
    }
    return output;
}

void assert_cli_run_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
);

auto read_command_output(std::string const& command) -> std::string {
    std::array<char, 256> buffer {};
    std::string output;

    FILE* pipe = popen(command.c_str(), "r");
    assert(pipe != nullptr);

    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
    }

    auto status = pclose(pipe);
    if (status != 0) {
        std::fprintf(stderr, "command failed: %s\n", command.c_str());
    }
    assert(status == 0);
    return normalize_generated_symbols_for_shape_assertions(std::move(output));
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
    if (status == 0) {
        std::cerr << "command unexpectedly succeeded: " << command << "\n";
    }
    assert(status != 0);
    return output;
}

auto occurrence_count(std::string_view text, std::string_view needle) -> std::size_t {
    if (needle.empty()) {
        return 0;
    }

    auto count = std::size_t {0};
    auto offset = std::size_t {0};
    while (offset <= text.size()) {
        auto const found = text.find(needle, offset);
        if (found == std::string_view::npos) {
            break;
        }

        ++count;
        offset = found + needle.size();
    }

    return count;
}

auto find_final_outer_drop(
    std::string const& output,
    std::string_view owner_name,
    std::size_t after
) -> std::size_t {
    return output.find("call void @__orison_owned_cleanup.Outer(ptr %" + std::string {owner_name} + ".addr)", after);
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

template <typename SourceLines>
void assert_cli_emit_llvm_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    SourceLines const& lines,
    std::string_view expected_message
) {
    write_lines(path, lines);

    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_failing_command_output(command);
    assert(output.find(expected_message) != std::string::npos);
}

void assert_cli_emit_llvm_existing_fixture_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_failing_command_output(command);
    assert(output.find(expected_message) != std::string::npos);
}

void assert_cli_emit_llvm_owned_parameter_missing_drop_boundary(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto emit_command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(emit_command);
    assert(output.find("define i64 @count_items__Payload({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate") != std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);

    auto run_command = executable.string() + " run " + path.string();
    auto status = std::system(run_command.c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 1);
}

void assert_cli_emit_llvm_failure_containing_without(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message,
    std::string_view rejected_message
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_failing_command_output(command);
    assert(output.find(expected_message) != std::string::npos);
    assert(output.find(rejected_message) == std::string::npos);
    assert(output.find("unsupported expression: use after move") == std::string::npos);
}

void assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message,
    std::string_view rejected_message
) {
    assert_cli_emit_llvm_failure_containing_without(
        executable,
        path,
        expected_message,
        rejected_message
    );
}

void assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message
) {
    assert_cli_emit_llvm_failure_containing_without(
        executable,
        path,
        expected_message,
        "lowering does not yet support this return expression"
    );
}

void assert_cli_emit_llvm_runtime_indexed_fixed_constructor_reuse_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message
) {
    assert_cli_emit_llvm_failure_containing_without(
        executable,
        path,
        expected_message,
        "lowering does not yet support this return expression"
    );
}

void assert_cli_emit_llvm_existing_fixture_short_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view expected_message
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_failing_command_output(command);
    assert(output.find(expected_message) != std::string::npos);
    assert(output.find("lowering does not yet support this return expression") == std::string::npos);
    assert(output.find("lowering does not yet support this final control-flow statement") == std::string::npos);
    assert(output.find("if then arm lowering failed") == std::string::npos);
    assert(output.find("switch case lowering failed") == std::string::npos);
}

void assert_cli_run_existing_fixture_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " run " + path.string();
    auto output = read_failing_command_output(command);
    static_cast<void>(output);
}

void assert_cli_computed_dynamic_array_owner_mismatch_production_failures(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base,
    std::string_view expected_message
) {
    for (auto const& command : {
             executable.string() + " run " + path.string(),
             executable.string() + " --emit-llvm " + path.string(),
             executable.string() + " --emit-object " + path.string() + " -o " + output_base.string() + ".o",
             executable.string() + " --build " + path.string() + " -o " + output_base.string() + "_build",
        }) {
        auto output = read_failing_command_output(command);
        assert(
            output.find(
                "computed DynamicArray iterable of type 'DynamicArray"
            ) != std::string::npos
        );
        assert(
            output.find("requires a proven single descriptor owner") != std::string::npos
        );
        assert(
            output.find(
                "computed DynamicArray owner mismatch: expected one cleanup owner; branches resolve to"
            ) != std::string::npos
        );
        assert(output.find(expected_message) != std::string::npos);
        assert(
            output.find(
                "computed DynamicArray production emission gate plan ownership join blocked"
            ) != std::string::npos
        );
        assert(output.find("computed DynamicArray cleanup owner unproven") == std::string::npos);
    }
}

void assert_cli_production_failures_containing_without(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base,
    std::string_view expected_message,
    std::string_view rejected_message
) {
    for (auto const& command : {
             executable.string() + " run " + path.string(),
             executable.string() + " --emit-llvm " + path.string(),
             executable.string() + " --emit-object " + path.string() + " -o " + output_base.string() + ".o",
             executable.string() + " --build " + path.string() + " -o " + output_base.string() + "_build",
         }) {
        auto output = read_failing_command_output(command);
        assert(output.find(expected_message) != std::string::npos);
        assert(output.find(rejected_message) == std::string::npos);
        assert(output.find("unsupported expression: use after move") == std::string::npos);
    }
}

void assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base,
    std::string_view expected_message
) {
    assert_cli_production_failures_containing_without(
        executable,
        path,
        output_base,
        expected_message,
        "lowering does not yet support this return expression"
    );
}

void assert_cli_receiver_method_chain_reuse_production_failures(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base,
    std::string_view expected_message,
    std::string_view rejected_message
) {
    assert_cli_production_failures_containing_without(
        executable,
        path,
        output_base,
        expected_message,
        rejected_message
    );
}

void assert_cli_runtime_indexed_fixed_constructor_reuse_production_failures(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base,
    std::string_view expected_message
) {
    assert_cli_production_failures_containing_without(
        executable,
        path,
        output_base,
        expected_message,
        "lowering does not yet support this return expression"
    );
}

void assert_cli_runtime_indexed_cleanup_audit_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find("runtime-index cleanup audit entries 1") != std::string::npos);
    assert(output.find(
        "runtime-index partial owner owner holder.items index index element Inner moved Inner "
        "cleanup skip-moved-element constructor-move enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup capability owner holder.items index index element Inner "
        "proof-ready true sketch-ready true prerequisites ready production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup owner holder.items index index element Inner moved Inner "
        "member-path none"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup proof owner holder.items index index element Inner moved Inner "
        "member-path none"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module verification metadata available verifications 1 "
        "candidate-functions found candidate-match true replacement-targets unique"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready "
        "insertion-preview ready candidate ready candidate-verification verified "
        "module-mutation enabled function-integration ready splice-conflicts 0 "
        "splice-conflict-check clear ir-shape ready member-cleanup-promotion not-integrated "
        "member-promotions 0 production ready"
    ) != std::string::npos);
    assert(output.find("promoted-view") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_dynamic_array_cleanup_audit_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find("runtime-index cleanup audit entries 1") != std::string::npos);
    assert(output.find(
        "runtime-index partial owner owner items index index element Inner moved Inner "
        "cleanup skip-moved-element constructor-move enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup emission-plan owner items index index element Inner "
        "operations 5 prerequisites ready production-gate requested production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module verification metadata available verifications 1 "
        "candidate-functions found candidate-match true replacement-targets unique"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready "
        "insertion-preview ready candidate ready candidate-verification verified "
        "module-mutation enabled function-integration ready splice-conflicts 0 "
        "splice-conflict-check clear ir-shape ready member-cleanup-promotion not-integrated "
        "member-promotions 0 production ready"
    ) != std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_dynamic_array_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto bounds_branch = output.find(
        "br i1 %items.dynamic_array_index4.in_bounds, "
        "label %dynamic_array.index.in_bounds.2, label %dynamic_array.index.out_of_bounds.2"
    );
    auto value_load = output.find(
        "%items.dynamic_array_index4.value = load %record.Inner, "
        "ptr %items.dynamic_array_index4.element.addr"
    );
    auto outer_store = output.find("store %record.Outer %tmp5, ptr %outer.addr");
    auto cleanup_branch = output.find("br label %items.runtime_cleanup.entry");
    auto cleanup_entry = output.find("items.runtime_cleanup.entry:");
    auto live_drop = output.find("call void @__orison_owned_cleanup.Inner(ptr %items.runtime_cleanup.element.addr)");
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.runtime_cleanup.data, i64 4, "
        "i64 %items.runtime_cleanup.capacity)"
    );
    assert(bounds_branch != std::string::npos);
    assert(value_load != std::string::npos);
    assert(outer_store != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(cleanup_entry != std::string::npos);
    assert(live_drop != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find(
        "br label %items.runtime_cleanup.entry\n"
        "dynamic_array.index.out_of_bounds.2:"
    ) == std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_dynamic_array_default_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("br label %items.runtime_cleanup.entry") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.runtime_cleanup.data, i64 4, "
        "i64 %items.runtime_cleanup.capacity)"
    ) != std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("default runtime-index constructor move gate requires a static-length owner") ==
        std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_dynamic_array_default_sibling_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto sibling_branch = output.find(
        "br i1 %items.dynamic_array_element_path6.in_bounds, "
        "label %dynamic_array.element_path.in_bounds.3, label %dynamic_array.element_path.out_of_bounds.3"
    );
    auto sibling_load = output.find("%tmp8 = load i32, ptr %tmp7");
    auto cleanup_branch = output.find("br label %items.runtime_cleanup.entry");
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.runtime_cleanup.data, i64 4, "
        "i64 %items.runtime_cleanup.capacity)"
    );
    assert(sibling_branch != std::string::npos);
    assert(sibling_load != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find(
        "br label %items.runtime_cleanup.entry\n"
        "dynamic_array.element_path.out_of_bounds.3:"
    ) == std::string::npos);
    assert(output.find("default runtime-index constructor move gate requires a static-length owner") ==
        std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_dynamic_array_default_computed_sibling_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find(" = add i64 %index, %zero") != std::string::npos);
    assert(output.find("%items.runtime_cleanup.skip_moved = icmp eq i64 %items.runtime_cleanup.index, %tmp") !=
        std::string::npos);
    assert(output.find("%items.runtime_cleanup.skip_moved = icmp eq i64 %items.runtime_cleanup.index, %(index + zero)") ==
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %items.runtime_cleanup.data, i64 4, ") !=
        std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_multi_candidate_cleanup_audit_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find("runtime-index cleanup audit entries 1") != std::string::npos);
    assert(output.find(
        "runtime-index partial owner owner holder.items index index element Inner moved Inner cleanup "
        "skip-moved-element constructor-move enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module verification metadata available verifications 2 "
        "candidate-functions found candidate-match true replacement-targets unique"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready "
        "insertion-preview ready candidate ready candidate-verification verified "
        "module-mutation enabled function-integration ready splice-conflicts 0 "
        "splice-conflict-check clear ir-shape ready member-cleanup-promotion not-integrated "
        "member-promotions 0 production ready"
    ) != std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_same_function_cleanup_audit_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find("runtime-index cleanup audit entries 2") != std::string::npos);
    assert(output.find(
        "runtime-index partial owner owner first_holder.items index first_index element Inner moved Inner cleanup "
        "skip-moved-element constructor-move enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index partial owner owner second_holder.items index second_index element Inner moved Inner cleanup "
        "skip-moved-element constructor-move enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module verification metadata available verifications 2 "
        "candidate-functions found candidate-match true replacement-targets unique"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module mutation requested true candidate-verified true "
        "replacement-targets unique mutation-applied true module-matches-candidate true"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready "
        "insertion-preview ready candidate ready candidate-verification verified "
        "module-mutation enabled function-integration ready splice-conflicts 0 "
        "splice-conflict-check clear ir-shape ready member-cleanup-promotion not-integrated "
        "member-promotions 0 production ready blocker-count 0 blocker-kind none"
    ) != std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness blocker index") == std::string::npos);
    assert(output.find("diagnostic runtime-index cleanup blocked") == std::string::npos);
    assert(output.find("promoted-view") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_scalar_same_function_cleanup_audit_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    assert_cli_runtime_indexed_same_function_cleanup_audit_fixture_success(executable, path);

    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup function-module mutation requested true candidate-verified true "
        "replacement-targets unique mutation-applied true module-matches-candidate true "
        "composition-failure none"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready "
        "insertion-preview ready candidate ready candidate-verification verified "
        "module-mutation enabled function-integration ready splice-conflicts 0 "
        "splice-conflict-check clear ir-shape ready member-cleanup-promotion not-integrated "
        "member-promotions 0 production ready blocker-count 0 blocker-kind none"
    ) != std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness blocker index") == std::string::npos);
    assert(output.find("diagnostic runtime-index cleanup blocked") == std::string::npos);
}

void assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @select_both(i1 %skip_first, i1 %skip_second)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Payload(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Inner(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Holder(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.SelectedInner(ptr %value)") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %Inner.drop.values.drop.element.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %Inner.drop.values.cleanup.data") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %Holder.drop.items.drop.element.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %SelectedInner.drop.item.addr)") !=
        std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("  br label %first_holder.items.runtime_cleanup.entry\n") != std::string::npos);
    assert(output.find("  br label %second_holder.items.runtime_cleanup.entry\n") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %first_holder.items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %second_holder.items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_scalar_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @select_both(i1 %skip_first, i1 %skip_second)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Inner(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Holder(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.SelectedInner(ptr %value)") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate") == std::string::npos);
    assert(output.find("  br label %first_holder.items.runtime_cleanup.entry\n") != std::string::npos);
    assert(output.find("  br label %second_holder.items.runtime_cleanup.entry\n") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %first_holder.items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Inner(ptr %second_holder.items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_nested_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @select_outer(i64 %index)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.SelectedOuter(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Outer(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Inner(ptr %value)") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer(ptr %SelectedOuter.drop.item.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.SelectedOuter(ptr %selected.addr)") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer(ptr %outers.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("%outers.owned_cleanup.element") == std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_choice_payload_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @select_outer(i64 %index)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Holder(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Outer(ptr %value)") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Inner(ptr %value)") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Holder(ptr %holder.addr)") == std::string::npos);
    assert(output.find("br label %holder.items.runtime_cleanup.entry") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer(ptr %holder.items.runtime_cleanup.element.addr)") !=
        std::string::npos);
    assert(output.find("%selected.Some.item.item.values.choice_dynamic_array_cleanup") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %selected.Some.item.item.values.choice_dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %selected.Some.item.item.values.choice_dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find("runtime-index cleanup module-ir production-readiness") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto object = orison::lowering::LlvmObjectEmitter {}.emit(output);
    assert(!object.has_errors());

    auto link = orison::link::HostLinker {}.link(object.object_bytes, output_path, std::vector<std::string> {});
    assert(!link.has_errors());
    assert(std::filesystem::file_size(output_path) > 0);
}

void assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_path
) {
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links(executable, path, output_path);
    auto status = std::system(output_path.string().c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

void assert_cli_runtime_indexed_constructor_fixed_array_guard_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view index_literal
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto expected_index_value_left = "%" + std::string {"index"} + " = add i64 " +
        std::string {index_literal} + ", 0";
    auto expected_index_value_right = "%" + std::string {"index"} + " = add i64 0, " +
        std::string {index_literal};
    auto declaration = output.find("declare void @__orison_dynamic_array_bounds_failed()");
    auto index_value = output.find(expected_index_value_left);
    if (index_literal == "2") {
        index_value = output.find("define i32 @exercise(i64 %index)");
        assert(output.find("call i32 @exercise(i64 2)") != std::string::npos);
    }
    if (index_value == std::string::npos) {
        index_value = output.find(expected_index_value_right);
    }
    auto bounds_check = output.find(".in_bounds = icmp ult i64 %index, 2", index_value);
    auto copied_array_gep = output.find("getelementptr [2 x %record.Inner], ptr %tmp", bounds_check);
    auto selected_load = output.find("load %record.Inner, ptr %tmp", copied_array_gep);
    auto source_gep = output.find("getelementptr [2 x %record.Inner], ptr %tmp", selected_load);
    auto zero_source = output.find("store %record.Inner zeroinitializer, ptr %tmp", source_gep);
    auto cleanup = output.find("br label %holder.items.runtime_cleanup.entry", zero_source);
    assert(declaration != std::string::npos);
    assert(index_value != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(output.find("fixed_array.index.out_of_bounds.", bounds_check) != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()", bounds_check) != std::string::npos);
    assert(copied_array_gep != std::string::npos);
    assert(selected_load != std::string::npos);
    assert(source_gep != std::string::npos);
    assert(zero_source != std::string::npos);
    assert(cleanup != std::string::npos);
}

void assert_cli_emit_llvm_fixture_links_and_runs(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto object = orison::lowering::LlvmObjectEmitter {}.emit(output);
    assert(!object.has_errors());

    auto link = orison::link::HostLinker {}.link(object.object_bytes, output_path, std::vector<std::string> {});
    assert(!link.has_errors());
    assert(std::filesystem::file_size(output_path) > 0);

    auto status = std::system(output_path.string().c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

void assert_cli_emit_object_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_path
) {
    auto command = executable.string() + " --emit-object " + path.string() + " -o " + output_path.string();
    auto output = read_command_output(command);
    assert(output.empty());
    assert(std::filesystem::file_size(output_path) > 0);
}

void assert_cli_build_fixture_runs(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_path
) {
    auto command = executable.string() + " --build " + path.string() + " -o " + output_path.string();
    auto output = read_command_output(command);
    assert(output.empty());
    assert(std::filesystem::file_size(output_path) > 0);

    auto status = std::system(output_path.string().c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

void assert_cli_dynamic_array_owned_result_fixture_full_production_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::filesystem::path const& output_base
) {
    assert_cli_run_fixture_success(executable, path);
    assert_cli_emit_llvm_fixture_links_and_runs(executable, path, output_base);
    assert_cli_emit_object_fixture_success(executable, path, output_base.string() + ".o");
    assert_cli_build_fixture_runs(executable, path, output_base.string() + "_build");
}

void assert_cli_runtime_indexed_constructor_move_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion not-required "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 member-rewrite-records 1"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find("runtime-index member cleanup promotion blocker owner holder.items") == std::string::npos);
    assert(output.find("runtime-index member cleanup production-readiness owner holder.items") == std::string::npos);
    assert(output.find("member-cleanup-promotion ready") == std::string::npos);
}

void assert_cli_runtime_indexed_constructor_move_plan_metadata(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view owner_llvm_type,
    std::string_view static_length,
    std::string_view descriptor_owner,
    std::string_view static_length_ready
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move plan owner items index index element Inner "
        "element-llvm %record.Inner owner-llvm " + std::string(owner_llvm_type) +
        " static-length " + std::string(static_length) +
        " element-size 4 drop-callee __orison_owned_cleanup.Inner operation-count 5 "
        "descriptor-owner " + std::string(descriptor_owner) +
        " static-length-ready " + std::string(static_length_ready) +
        " production enabled"
    ) != std::string::npos);
}

void assert_cli_runtime_indexed_constructor_move_ir_shape(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view line_count,
    std::string_view descriptor_storage,
    std::string_view inline_storage,
    std::string_view descriptor_load,
    std::string_view descriptor_gep,
    std::string_view inline_gep,
    std::string_view zero_store,
    std::string_view descriptor_zero_store,
    std::string_view deallocate
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move ir-shape owner items lines " +
        std::string(line_count) +
        " common-loop ready condition-blocks 1 live-check-blocks 1 skip-blocks 1 "
        "drop-blocks 1 continue-blocks 1 exit-blocks 1 drop-call ready "
        "descriptor-storage " + std::string(descriptor_storage) +
        " inline-storage " + std::string(inline_storage) +
        " descriptor-load " + std::string(descriptor_load) +
        " descriptor-gep " + std::string(descriptor_gep) +
        " inline-gep " + std::string(inline_gep) +
        " zero-store " + std::string(zero_store) +
        " descriptor-zero-store " + std::string(descriptor_zero_store) +
        " deallocate " + std::string(deallocate)
    ) != std::string::npos);
}

void assert_cli_runtime_indexed_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 "
        "member-rewrite-records 1 diagnostic none"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find("member-module-ir-shape-detail") == std::string::npos);
    assert(output.find("runtime-index cleanup constructor-move plan owner items") == std::string::npos);
    assert(output.find("runtime-index cleanup constructor-move ir-shape owner items") == std::string::npos);
    assert(output.find(
        "runtime-index member cleanup helper-drop-bindings owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-module-mutation") == std::string::npos);
    assert(output.find("blocker production-member-cleanup") == std::string::npos);
    assert(output.find(
        "runtime-index member cleanup mutation-production-readiness owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-ir-mutation ") == std::string::npos);
    assert(output.find("blocker production-member-cleanup-ir-mutation ") == std::string::npos);
    assert(output.find(
        "runtime-index member cleanup mutation rewrite promotion-status owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup execution-summary owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_member_cleanup_audit_distinguishes_promoted_readiness(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --runtime-indexed-cleanup-audit " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup function-module verification metadata available verifications 1 "
        "candidate-functions found candidate-match true replacement-targets unique module-changed true "
        "separate-module true splice-conflicts 0 composition-failures 0 first-composition-failure none "
        "llvm-ran true llvm-passed true verified true verified-count 1 llvm-verified-count 1 diagnostics 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index cleanup function-module mutation requested true candidate-verified true "
        "replacement-targets unique mutation-applied true module-matches-candidate true composition-failure none "
        "apply-stages available branch-replacements true cleanup-cfg-appended true phi-retargeted true "
        "llvm-passed true diagnostics 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup owner items index (index + zero) element Wrap moved Inner "
        "member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "owner-known true index-known true element-type-known true moved-type-known true "
        "member-path-known true cleanup-element-matches-move false member-granular-required true "
        "prerequisites missing production disabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup proof owner items index (index + zero) element Wrap moved Inner "
        "member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "plan-ready true whole-element-cleanup-matches-move false member-cleanup-required true "
        "member-scope-proven true whole-element-cleanup-blocked true prerequisites met production disabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup emission-sketch owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "proof-ready true report-only true production-emission disabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup target owner items index (index + zero) element Wrap moved Inner "
        "member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "operation drop-live-member-siblings drop-metadata __orison_member_cleanup.Wrap.except.box.item "
        "metadata ready production disabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup emission-gate owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "sketch-ready true member-drop-metadata ready ir-insertion ready "
        "prerequisites met production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup ir-insertion-plan owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "target-metadata ready insertion-points named report-only false production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup ir-composition-plan owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "insertion-plan ready block-topology ready preview-operations ready "
        "report-only false production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup cfg-slice owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "composition ready slice rendered report-only false production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup function-rewrite-candidate owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "candidate available verification verified report-only false production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup function-rewrite-edit-script-plan owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "edit-script ready report-only false production enabled"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup function-rewrite-edit-script-validation owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "validation ready report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup function-rewrite-staged-apply-plan owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "staged-apply ready branch-applied true cfg-appended true phi-applied true "
        "report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup module-mutation-gate owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "module-mutation enabled production-member-cleanup enabled prerequisites met production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup promotion-checklist owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "promotion ready report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup promotion-seam owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "mutation-seam selected ir-mutation enabled production-gate enabled promotion ready "
        "report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup mutation-operation-plan owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "operations-ready ready operations-applied true report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find("operation branch-replacement ready true applied true") != std::string::npos);
    assert(output.find("operation cfg-append ready true applied true") != std::string::npos);
    assert(output.find("operation phi-retarget ready true applied true") != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup mutation-operation-validation owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "validation ready report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup mutation-conflict-detection owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item"
    ) != std::string::npos);
    assert(output.find(
        "conflict-free true apply-allowed true report-only false production enabled blockers 0"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup promotion-seam owner items index (index + zero) "
        "element Wrap moved Inner member-path box.item source-line 37 source-text "
        "var outer: Outer = Outer(items[index + zero].box.item) checklist ready mutation-seam selected "
        "ir-mutation enabled production-gate enabled promotion ready report-only false production enabled blockers 1"
    ) == std::string::npos);
    assert(output.find("blocker member-cleanup-ir-insertion") == std::string::npos);
    assert(output.find("runtime-index member cleanup promoted-view production-readiness") == std::string::npos);
    assert(output.find("runtime-index member cleanup production blocker owner items") == std::string::npos);
    assert(output.find("runtime-index member cleanup edit-script validation diagnostic owner items") ==
        std::string::npos);
    assert(output.find("runtime-index member cleanup staged-apply diagnostic owner items") == std::string::npos);
    assert(output.find("runtime-index member cleanup module-mutation diagnostic owner items") == std::string::npos);
    assert(output.find("runtime-index member cleanup mutation production blocker owner items") == std::string::npos);
    assert(output.find(
        "runtime-index cleanup module-ir production-readiness insertion-gate ready insertion-preview ready "
        "candidate ready candidate-verification verified module-mutation enabled function-integration ready "
        "splice-conflicts 0 splice-conflict-check clear ir-shape ready member-cleanup-promotion integrated"
    ) != std::string::npos);
    assert(output.find("runtime-index cleanup promoted-view module-ir production-readiness") == std::string::npos);
}

void assert_cli_runtime_indexed_two_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 2 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 2 member-gate-records 2 member-mutation-records 2 "
        "member-rewrite-records 2 diagnostic none"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find("runtime-index member cleanup production-readiness owner left_items") != std::string::npos);
    assert(output.find("runtime-index member cleanup production-readiness owner right_items") != std::string::npos);
    assert(output.find("blocker blocked-rewrite-promotion") == std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_branch_computed_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 "
        "member-rewrite-records 1 diagnostic none"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner items index choose_index(true) "
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-module-mutation") == std::string::npos);
    assert(output.find("blocker production-member-cleanup") == std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_switch_computed_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 "
        "member-rewrite-records 1 diagnostic none"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner items index choose_index(1 as UInt32) "
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-module-mutation") == std::string::npos);
    assert(output.find("blocker production-member-cleanup") == std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_choice_payload_computed_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 "
        "member-rewrite-records 1 diagnostic none"
    ) != std::string::npos);
    assert(output.find("diagnostic none member-module-ir-shape ready") != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner items index (index + zero) "
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-module-mutation") == std::string::npos);
    assert(output.find("blocker production-member-cleanup") == std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_choice_payload_nested_computed_member_cleanup_readiness_fixture_ready(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command =
        executable.string() + " --runtime-indexed-constructor-move-production-readiness " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "runtime-index cleanup constructor-move production-readiness "
        "constructor-move enabled partial-ownership accepted cleanup-proof ready cleanup-production enabled "
        "capability-count 1 ordinary-emit accepted member-cleanup-promotion ready "
        "member-production-records 1 member-gate-records 1 member-mutation-records 1 "
        "member-rewrite-records 1 diagnostic none"
    ) != std::string::npos);
    assert(output.find(
        "runtime-index member cleanup production-readiness owner holder.items index (index + zero) "
    ) != std::string::npos);
    assert(output.find("blocker member-cleanup-module-mutation") == std::string::npos);
    assert(output.find("blocker production-member-cleanup") == std::string::npos);
    assert(output.find("blocker member-cleanup-mutation-rewrite-not-authorized") == std::string::npos);
}

void assert_cli_runtime_indexed_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "define void @__orison_member_cleanup.Wrap.except.box.item(ptr %value)"
    ) != std::string::npos);
    assert(output.find(
        "%Wrap.member_cleanup.box.left.addr = getelementptr %record.Box, ptr "
        "%Wrap.member_cleanup.box.addr, i32 0, i32 0"
    ) != std::string::npos);
    assert(output.find(
        "call void @__orison_owned_cleanup.Left(ptr %Wrap.member_cleanup.box.left.addr)"
    ) != std::string::npos);
    assert(output.find(
        "call void @__orison_member_cleanup.Wrap.except.box.item(ptr %items.member_cleanup.moved.addr)"
    ) != std::string::npos);
    assert(output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.member_cleanup.cleanup.data, i64 20, "
        "i64 %items.member_cleanup.cleanup.capacity)"
    ) != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
}

void assert_cli_runtime_indexed_single_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_expression = output.find("%tmp6 = add i64 %index, %zero");
    auto moved_member_load = output.find("%tmp9 = load %record.Inner, ptr %tmp8");
    auto cleanup_branch = output.find("br label %items.member_cleanup.entry");
    auto skip_moved = output.find(
        "%items.member_cleanup.is_moved = icmp eq i64 %items.member_cleanup.index, %tmp6"
    );
    auto member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %items.member_cleanup.moved.addr)"
    );
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.member_cleanup.cleanup.data, i64 4, "
        "i64 %items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("define void @__orison_member_cleanup.Box.except.item(ptr %value)") !=
        std::string::npos);
    assert(output.find("; no sibling cleanup targets for %record.Box except item") != std::string::npos);
    assert(index_expression != std::string::npos);
    assert(moved_member_load != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(skip_moved != std::string::npos);
    assert(member_helper != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_branch_computed_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto choose_call = output.find("%tmp6 = call i64 @choose_index(i1 1)");
    auto moved_member_load = output.find("%tmp9 = load %record.Inner, ptr %tmp8");
    auto cleanup_branch = output.find("br label %items.member_cleanup.entry");
    auto skip_moved = output.find(
        "%items.member_cleanup.is_moved = icmp eq i64 %items.member_cleanup.index, %tmp6"
    );
    auto member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %items.member_cleanup.moved.addr)"
    );
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.member_cleanup.cleanup.data, i64 4, "
        "i64 %items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("define i64 @choose_index(i1 %left)") != std::string::npos);
    assert(output.find("define void @__orison_member_cleanup.Box.except.item(ptr %value)") !=
        std::string::npos);
    assert(occurrence_count(output, "define void @__orison_member_cleanup.Box.except.item(ptr %value)") == 1);
    assert(occurrence_count(output, "call void @__orison_member_cleanup.Box.except.item(ptr %") == 1);
    assert(output.find("; no sibling cleanup targets for %record.Box except item") != std::string::npos);
    assert(choose_call != std::string::npos);
    assert(moved_member_load != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(skip_moved != std::string::npos);
    assert(member_helper != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_switch_computed_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto choose_call = output.find("%tmp6 = call i64 @choose_index(i32 1)");
    auto moved_member_load = output.find("%tmp9 = load %record.Inner, ptr %tmp8");
    auto cleanup_branch = output.find("br label %items.member_cleanup.entry");
    auto skip_moved = output.find(
        "%items.member_cleanup.is_moved = icmp eq i64 %items.member_cleanup.index, %tmp6"
    );
    auto member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %items.member_cleanup.moved.addr)"
    );
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.member_cleanup.cleanup.data, i64 4, "
        "i64 %items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("define i64 @choose_index(i32 %selector)") != std::string::npos);
    assert(output.find("switch i32 %selector, label %switch.default.0") != std::string::npos);
    assert(output.find("define void @__orison_member_cleanup.Box.except.item(ptr %value)") !=
        std::string::npos);
    assert(occurrence_count(output, "define void @__orison_member_cleanup.Box.except.item(ptr %value)") == 1);
    assert(occurrence_count(output, "call void @__orison_member_cleanup.Box.except.item(ptr %") == 1);
    assert(output.find("; no sibling cleanup targets for %record.Box except item") != std::string::npos);
    assert(choose_call != std::string::npos);
    assert(moved_member_load != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(skip_moved != std::string::npos);
    assert(member_helper != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_choice_payload_computed_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto payload_switch = output.find("switch i32 %tmp0, label %switch.unreachable.0");
    auto index_expression = output.find("%tmp2 = add i64 %index, %zero");
    auto bounds_trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto moved_member_load = output.find("%tmp5 = load %record.Inner, ptr %tmp4");
    auto packet_choice_cleanup = output.find("%packet.choice_dynamic_array_cleanup");
    auto cleanup_branch = output.find("br label %items.member_cleanup.entry");
    auto skip_moved = output.find(
        "%items.member_cleanup.is_moved = icmp eq i64 %items.member_cleanup.index, %tmp2"
    );
    auto member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %items.member_cleanup.moved.addr)"
    );
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.member_cleanup.cleanup.data, i64 4, "
        "i64 %items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("define i32 @consume({ i32, { ptr, i64, i64 } } %packet)") != std::string::npos);
    assert(output.find("define void @__orison_member_cleanup.Box.except.item(ptr %value)") !=
        std::string::npos);
    assert(output.find("items.dynamic_array_cleanup") == std::string::npos);
    assert(payload_switch != std::string::npos);
    assert(index_expression != std::string::npos);
    assert(bounds_trap != std::string::npos);
    assert(moved_member_load != std::string::npos);
    assert(packet_choice_cleanup != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(skip_moved != std::string::npos);
    assert(member_helper != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_choice_payload_nested_computed_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto packet_choice_cleanup = output.find("%packet.choice_dynamic_array_cleanup");
    auto cleanup_branch = output.find("br label %holder.items.member_cleanup.entry");
    auto descriptor_load = output.find(
        "%holder.items.member_cleanup.descriptor = load { ptr, i64, i64 }, ptr %tmp2"
    );
    auto skip_moved = output.find(
        "%holder.items.member_cleanup.is_moved = icmp eq i64 %holder.items.member_cleanup.index, %tmp3"
    );
    auto member_helper = output.find(
        "call void @__orison_member_cleanup.Wrap.except.box.item(ptr %holder.items.member_cleanup.moved.addr)"
    );
    auto deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %holder.items.member_cleanup.cleanup.data, i64 20, "
        "i64 %holder.items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("define i32 @consume({ i32, %record.Holder } %packet)") != std::string::npos);
    assert(output.find("define void @__orison_member_cleanup.Wrap.except.box.item(ptr %value)") !=
        std::string::npos);
    assert(output.find("holder.items.choice_dynamic_array_cleanup") == std::string::npos);
    assert(output.find("holder.items.dynamic_array_cleanup") == std::string::npos);
    assert(packet_choice_cleanup != std::string::npos);
    assert(cleanup_branch != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(skip_moved != std::string::npos);
    assert(member_helper != std::string::npos);
    assert(deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_two_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto left_index_expression = output.find("%tmp6 = add i64 %left_index, %left_zero");
    auto left_moved_member_load = output.find("%tmp9 = load %record.Inner, ptr %tmp8");
    auto left_cleanup_branch = output.find("br label %left_items.member_cleanup.entry");
    auto left_skip_moved = output.find(
        "%left_items.member_cleanup.is_moved = icmp eq i64 %left_items.member_cleanup.index, %tmp6"
    );
    auto left_member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %left_items.member_cleanup.moved.addr)"
    );
    auto left_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %left_items.member_cleanup.cleanup.data, i64 4, "
        "i64 %left_items.member_cleanup.cleanup.capacity)"
    );
    auto right_index_expression = output.find("%tmp17 = add i64 %right_index, %right_zero");
    auto right_moved_member_load = output.find("%tmp20 = load %record.Inner, ptr %tmp19");
    auto right_cleanup_entry = output.find("right_items.member_cleanup.entry:");
    auto right_skip_moved = output.find(
        "%right_items.member_cleanup.is_moved = icmp eq i64 %right_items.member_cleanup.index, %tmp17"
    );
    auto right_member_helper = output.find(
        "call void @__orison_member_cleanup.Box.except.item(ptr %right_items.member_cleanup.moved.addr)"
    );
    auto right_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %right_items.member_cleanup.cleanup.data, i64 4, "
        "i64 %right_items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find(
        "define void @__orison_member_cleanup.Box.except.item(ptr %value)"
    ) != std::string::npos);
    assert(occurrence_count(output, "define void @__orison_member_cleanup.Box.except.item(ptr %value)") == 1);
    assert(occurrence_count(output, "call void @__orison_member_cleanup.Box.except.item(ptr %") == 2);
    assert(output.find("; no sibling cleanup targets for %record.Box except item") != std::string::npos);
    assert(left_index_expression != std::string::npos);
    assert(left_moved_member_load != std::string::npos);
    assert(left_cleanup_branch != std::string::npos);
    assert(left_skip_moved != std::string::npos);
    assert(left_member_helper != std::string::npos);
    assert(left_deallocate != std::string::npos);
    assert(right_index_expression != std::string::npos);
    assert(right_moved_member_load != std::string::npos);
    assert(right_cleanup_entry != std::string::npos);
    assert(right_skip_moved != std::string::npos);
    assert(right_member_helper != std::string::npos);
    assert(right_deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_runtime_indexed_two_nested_member_cleanup_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto left_index_expression = output.find("%tmp24 = add i64 %left_index, %left_zero");
    auto left_moved_member_load = output.find("%tmp28 = load %record.Inner, ptr %tmp27");
    auto left_cleanup_branch = output.find("br label %left_items.member_cleanup.entry");
    auto left_skip_moved = output.find(
        "%left_items.member_cleanup.is_moved = icmp eq i64 %left_items.member_cleanup.index, %tmp24"
    );
    auto left_member_helper = output.find(
        "call void @__orison_member_cleanup.Wrap.except.box.item(ptr %left_items.member_cleanup.moved.addr)"
    );
    auto left_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %left_items.member_cleanup.cleanup.data, i64 20, "
        "i64 %left_items.member_cleanup.cleanup.capacity)"
    );
    auto right_index_expression = output.find("%tmp54 = add i64 %right_index, %right_zero");
    auto right_moved_member_load = output.find("%tmp58 = load %record.Inner, ptr %tmp57");
    auto right_cleanup_entry = output.find("right_items.member_cleanup.entry:");
    auto right_skip_moved = output.find(
        "%right_items.member_cleanup.is_moved = icmp eq i64 %right_items.member_cleanup.index, %tmp54"
    );
    auto right_member_helper = output.find(
        "call void @__orison_member_cleanup.Wrap.except.box.item(ptr %right_items.member_cleanup.moved.addr)"
    );
    auto right_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %right_items.member_cleanup.cleanup.data, i64 20, "
        "i64 %right_items.member_cleanup.cleanup.capacity)"
    );
    assert(output.find("define void @__orison_member_cleanup.Wrap.except.box.item(ptr %value)") !=
        std::string::npos);
    assert(occurrence_count(output, "define void @__orison_member_cleanup.Wrap.except.box.item(ptr %value)") == 1);
    assert(occurrence_count(output, "call void @__orison_member_cleanup.Wrap.except.box.item(ptr %") == 2);
    assert(output.find("call void @__orison_owned_cleanup.Head(ptr %Wrap.member_cleanup.head.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Tail(ptr %Wrap.member_cleanup.tail.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Left(ptr %Wrap.member_cleanup.box.left.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Right(ptr %Wrap.member_cleanup.box.right.addr)") !=
        std::string::npos);
    assert(left_index_expression != std::string::npos);
    assert(left_moved_member_load != std::string::npos);
    assert(left_cleanup_branch != std::string::npos);
    assert(left_skip_moved != std::string::npos);
    assert(left_member_helper != std::string::npos);
    assert(left_deallocate != std::string::npos);
    assert(right_index_expression != std::string::npos);
    assert(right_moved_member_load != std::string::npos);
    assert(right_cleanup_entry != std::string::npos);
    assert(right_skip_moved != std::string::npos);
    assert(right_member_helper != std::string::npos);
    assert(right_deallocate != std::string::npos);
    assert(output.find("runtime-index member cleanup blocked") == std::string::npos);
    assert(output.find("lowering does not yet support") == std::string::npos);
}

void assert_cli_run_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " run " + path.string();
    auto output = read_command_output(command);
    assert(output.empty());
}

void assert_cli_emit_llvm_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @first__UInt32({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("define i64 @first__UInt64({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("call i32 @first__UInt32({ ptr, i64, i64 } %tmp") != std::string::npos);
    assert(output.find("call i64 @first__UInt64({ ptr, i64, i64 } %tmp") != std::string::npos);
    assert(output.find("getelementptr i32, ptr %values.dynamic_array_index") != std::string::npos);
    assert(output.find("getelementptr i64, ptr %values.dynamic_array_index") != std::string::npos);
}

void assert_cli_emit_llvm_owned_dynamic_array_generic_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i64 @count_items__Payload({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("call i64 @count_items__Payload({ ptr, i64, i64 } %tmp") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup"
    ) != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_owned_element_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(output.find(
        "define i32 @first_value__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find(
        "call i32 @first_value__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Box_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Box_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_owned_element_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Box_UInt32_ }") != std::string::npos);
    assert(output.find(
        "define i32 @first_inner_value__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find(
        "call i32 @first_inner_value__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Inner_UInt32_ = type { [2 x i32] }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Inner_UInt32_ }") != std::string::npos);
    assert(output.find(
        "define i32 @second_inner_item__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find(
        "call i32 @second_inner_item__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_call_result_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Inner_UInt32_ = type { [2 x i32] }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Inner_UInt32_ }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find(
        "define i32 @second_inner_item__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find(
        "call i32 @second_inner_item__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_local_call_result_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Inner_UInt32_ = type { [2 x i32] }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Inner_UInt32_ }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find(
        "define i32 @second_inner_item__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find("%tmp0 = call { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("%values.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } %tmp0, ptr %values.addr") != std::string::npos);
    assert(output.find(
        "call i32 @second_inner_item__UInt32({ ptr, i64, i64 } %tmp0)"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_ternary_call_result_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Inner_UInt32_ = type { [2 x i32] }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Inner_UInt32_ }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_left()") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_right()") != std::string::npos);
    assert(output.find(
        "define i32 @second_inner_item__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find(
        "call i32 @second_inner_item__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Inner_UInt32_ = type { [2 x i32] }") != std::string::npos);
    assert(output.find("%record.Outer_UInt32_ = type { %record.Inner_UInt32_ }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_left()") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_right()") != std::string::npos);
    assert(output.find(
        "define i32 @second_inner_item__UInt32({ ptr, i64, i64 } %values)"
    ) != std::string::npos);
    assert(output.find("%values.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } %tmp") != std::string::npos);
    assert(output.find(
        "call i32 @second_inner_item__UInt32({ ptr, i64, i64 } %tmp"
    ) != std::string::npos);
    assert(output.find(
        "getelementptr %record.Outer_UInt32_, ptr %values.dynamic_array_element_path"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Outer_UInt32_(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_call_result_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("define i32 @first__UInt32({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("%tmp0 = call { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("%tmp1 = call i32 @first__UInt32({ ptr, i64, i64 } %tmp0)") != std::string::npos);
    assert(output.find("ret { ptr, i64, i64 } %tmp1") != std::string::npos);
}

void assert_cli_emit_llvm_nested_call_result_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @first__UInt32({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("define i32 @consume__UInt32(i32 %value)") != std::string::npos);
    assert(output.find("%tmp1 = call i32 @first__UInt32({ ptr, i64, i64 } %tmp0)") != std::string::npos);
    assert(output.find("%tmp2 = call i32 @consume__UInt32(i32 %tmp1)") != std::string::npos);
}

void assert_cli_emit_llvm_local_call_result_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @first__UInt32({ ptr, i64, i64 } %values)") != std::string::npos);
    assert(output.find("define i32 @consume__UInt32(i32 %value)") != std::string::npos);
    assert(output.find("%value = add i32 0, %tmp1") != std::string::npos);
    assert(output.find("call i32 @consume__UInt32(i32 %value)") != std::string::npos);
}

void assert_cli_emit_llvm_generic_function_constructor_argument_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(output.find("define i32 @value__UInt32(%record.Box_UInt32_ %box)") != std::string::npos);
    assert(output.find("call i32 @value__UInt32(%record.Box_UInt32_ %tmp") != std::string::npos);
}

void assert_cli_emit_llvm_generic_function_ternary_constructor_argument_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(output.find("%tmp2 = phi %record.Box_UInt32_") != std::string::npos);
    assert(output.find("define i32 @value__UInt32(%record.Box_UInt32_ %box)") != std::string::npos);
    assert(output.find("call i32 @value__UInt32(%record.Box_UInt32_ %tmp") != std::string::npos);
}

void assert_cli_emit_llvm_generic_method_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i32 @select_value__UInt64(i64 %value)") != std::string::npos);
    assert(output.find("define i32 @method.UInt32.select__UInt64(i32 %this, i64 %value)") != std::string::npos);
    assert(output.find("define i32 @method.Box_UInt32_.value__UInt32(ptr %this)") != std::string::npos);
    assert(output.find("define i32 @method.Pair_UInt32__UInt64_.first__UInt32__UInt64(ptr %this)") != std::string::npos);
    assert(output.find("define %record.Pair_UInt32__UInt64_ @method.Box_Pair_UInt32__UInt64__.value__Pair_UInt32__UInt64_(ptr %this)") != std::string::npos);
    assert(output.find("call i32 @select_value__UInt64(i64 11)") != std::string::npos);
    assert(output.find("call i32 @method.UInt32.select__UInt64(i32 %seed, i64 9)") != std::string::npos);
    assert(output.find("call i32 @method.Box_UInt32_.value__UInt32(ptr %box.addr)") != std::string::npos);
    assert(output.find("call i32 @method.Pair_UInt32__UInt64_.first__UInt32__UInt64(ptr %pair.addr)") != std::string::npos);
}

void assert_cli_emit_llvm_generic_method_inferred_receiver_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(output.find("define i32 @method.Box_UInt32_.value__UInt32(ptr %this)") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_generic_method_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find(
        "define i64 @method.DynamicArray_UInt32_.count_with__Payload__UInt32(ptr %this, %record.Payload %value)"
    ) != std::string::npos);
    assert(output.find("ret i64 %this.dynamic_array_length0.value") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %this)") != std::string::npos);
    assert(output.find("ret i64 %this.dynamic_array_length0.value") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %this.") == std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_local_call_result_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("%tmp0 = call { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("define i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_call_result_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_ternary_call_result_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @make_left()") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_right()") != std::string::npos);
    assert(output.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("define i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_ternary_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @make_left()") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_right()") != std::string::npos);
    assert(output.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define void @__orison_owned_cleanup.Payload(ptr %value)") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @make_values()") != std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_Payload_.count__Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define void @__orison_owned_cleanup.Payload(ptr %value)") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_left()") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @make_right()") != std::string::npos);
    assert(output.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_append_statement_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define void @__orison_owned_cleanup.Payload(ptr %value)") != std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_method_chain_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp1.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp3") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp3") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_method_chain_append_statement_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload(ptr %dynamic_array_receiver_tmp3") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp1.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp3") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp3") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_method_chain_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("%tmp2 = phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } %tmp2, ptr %dynamic_array_receiver_tmp3.addr") !=
        std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp3.addr)") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp3.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp5") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp5") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_method_chain_append_statement_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("%tmp2 = phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } %tmp2, ptr %dynamic_array_receiver_tmp3.addr") !=
        std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp3.addr)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload(ptr %dynamic_array_receiver_tmp5.addr") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp3.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp5") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp5") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_field_method_chain_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.PayloadBox = type { { ptr, i64, i64 } }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call %record.PayloadBox @make_box()") != std::string::npos);
    assert(output.find("getelementptr %record.PayloadBox") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp4.addr)") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp4.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp6") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp6") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_field_method_chain_append_statement_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.PayloadBox = type { { ptr, i64, i64 } }") != std::string::npos);
    assert(output.find("define { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call %record.PayloadBox @make_box()") != std::string::npos);
    assert(output.find("getelementptr %record.PayloadBox") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload(ptr %dynamic_array_receiver_tmp4.addr)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload(ptr %dynamic_array_receiver_tmp6.addr") !=
        std::string::npos);
    assert(output.find("dynamic_array_receiver_tmp4.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp6") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp6") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view sibling_owner,
    std::string_view excluded_selected_owner = {}
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("dynamic_array_receiver_aggregate_tmp") != std::string::npos);
    assert(output.find(sibling_owner) != std::string::npos);
    if (!excluded_selected_owner.empty()) {
        assert(output.find(excluded_selected_owner) == std::string::npos);
    }
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_runtime_indexed_returned_aggregate_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find(".in_bounds = icmp ult i64 %row, 2") != std::string::npos);
    assert(output.find("fixed_array.index.out_of_bounds.") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("dynamic_array_receiver_aggregate_tmp0.grid.element1.element1.values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_dynamic_index") != std::string::npos);
    assert(output.find(".in_bounds = icmp ult i64 %index") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_dynamic_index") != std::string::npos);
    assert(output.find(".in_bounds = icmp ult i64 %index") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_aggregate_tmp") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_nested_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_dynamic_index") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_nested_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_dynamic_index") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    bool expect_append
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto selected_descriptor = output.find("returned_aggregate_receiver_descriptor");
    auto selected_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp", selected_descriptor);
    auto receiver_cleanup = output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp");
    auto root_cleanup = output.find("call void @__orison_owned_cleanup.Bucket(ptr %dynamic_array_receiver_aggregate_tmp");
    assert(selected_descriptor != std::string::npos);
    assert(selected_zero != std::string::npos);
    assert(receiver_cleanup != std::string::npos);
    assert(root_cleanup != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues, ptr %tmp") != std::string::npos);
    assert(output.find("BoxedValues.drop.primary.addr") != std::string::npos);
    assert(output.find("BoxedValues.drop.secondary.addr") != std::string::npos);
    assert(output.find("BoxedValues.drop.secondary.drop.element.addr") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues(ptr %Bucket.drop.box.addr)") !=
        std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
    if (expect_append) {
        assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    } else {
        assert(output.find("call i64 @method.DynamicArray_Payload_.count__Payload") != std::string::npos);
    }
}

void assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_sibling_descriptor_assignment_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto root_storage = output.find("%dynamic_array_receiver_aggregate_tmp");
    auto items_projection = output.find(".items.addr", root_storage);
    auto first_bounds_check = output.find(".items.dynamic_array_index", items_projection);
    auto second_bounds_check = output.find(".box.primary.dynamic_array_index", first_bounds_check);
    auto old_element_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp"
    );
    auto replacement_store = output.find("store %record.Payload");
    auto root_cleanup = output.find("call void @__orison_owned_cleanup.Bucket(ptr %dynamic_array_receiver_aggregate_tmp");
    assert(root_storage != std::string::npos);
    assert(items_projection != std::string::npos);
    assert(first_bounds_check != std::string::npos);
    assert(second_bounds_check != std::string::npos);
    assert(old_element_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
    assert(root_cleanup != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") == std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_returned_static_indexed_assignment_keeps_selected_cleanup(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto root_storage = output.find("%dynamic_array_receiver_aggregate_tmp");
    auto selected_index = output.find(".buckets.element0.values.dynamic_array_index", root_storage);
    auto old_element_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp"
    );
    auto replacement_store = output.find("store %record.Payload");
    auto selected_cleanup = output.find(
        ".buckets.element0.values.dynamic_array_cleanup"
    );
    auto sibling_cleanup = output.find(
        ".buckets.element1.values.dynamic_array_cleanup"
    );
    assert(root_storage != std::string::npos);
    assert(selected_index != std::string::npos);
    assert(old_element_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
    assert(selected_cleanup != std::string::npos);
    assert(sibling_cleanup != std::string::npos);
    assert(output.find("returned_aggregate_receiver_descriptor") == std::string::npos);
}

void assert_cli_emit_llvm_returned_nested_sibling_after_primary_cleanup_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto primary_element_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %returned.inner.primary.computed_dynamic_array_cleanup"
    );
    auto primary_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %returned.inner.primary.computed_for.",
        primary_element_cleanup
    );
    auto primary_zero = output.find(
        "store { ptr, i64, i64 } zeroinitializer, ptr %returned.inner.primary.addr",
        primary_deallocate
    );
    auto sibling_handoff = output.find(
        "call i32 @consume_values({ ptr, i64, i64 } %tmp",
        primary_zero
    );
    auto consume_values_start = output.find("define i32 @consume_values");
    auto main_start = output.find("define i32 @main", consume_values_start);
    auto callee_sibling_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %values.dynamic_array_cleanup",
        consume_values_start
    );
    auto callee_sibling_deallocate = output.find(
        "call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup",
        callee_sibling_cleanup
    );
    assert(primary_element_cleanup != std::string::npos);
    assert(primary_deallocate != std::string::npos);
    assert(primary_zero != std::string::npos);
    assert(sibling_handoff != std::string::npos);
    assert(consume_values_start != std::string::npos);
    assert(main_start != std::string::npos);
    assert(callee_sibling_cleanup != std::string::npos);
    assert(callee_sibling_deallocate != std::string::npos);
    assert(output.find("%returned.inner.sibling.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("%box.inner.primary.dynamic_array_cleanup") == std::string::npos);
    assert(output.find("%box.inner.sibling.dynamic_array_cleanup") == std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto root_storage = output.find("%dynamic_array_receiver_aggregate_tmp");
    auto group_bounds_check = output.find("%aggregate_path_index", root_storage);
    auto item_bounds_check = output.find("%aggregate_path_index", group_bounds_check + 1);
    auto dynamic_bounds_check = output.find(".groups.element.items.element.values.dynamic_array_index", item_bounds_check);
    auto old_element_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp"
    );
    auto replacement_store = output.find("store %record.Payload");
    auto sibling_cleanup_00 = output.find(
        ".groups.element0.items.element0.values.dynamic_array_cleanup"
    );
    auto sibling_cleanup_01 = output.find(
        ".groups.element0.items.element1.values.dynamic_array_cleanup"
    );
    auto sibling_cleanup_10 = output.find(
        ".groups.element1.items.element0.values.dynamic_array_cleanup"
    );
    auto selected_cleanup_11 = output.find(
        ".groups.element1.items.element1.values.dynamic_array_cleanup"
    );
    assert(root_storage != std::string::npos);
    assert(group_bounds_check != std::string::npos);
    assert(item_bounds_check != std::string::npos);
    assert(dynamic_bounds_check != std::string::npos);
    assert(old_element_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
    assert(sibling_cleanup_00 != std::string::npos);
    assert(sibling_cleanup_01 != std::string::npos);
    assert(sibling_cleanup_10 != std::string::npos);
    assert(selected_cleanup_11 != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_out_of_bounds_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string_view out_of_bounds_name,
    std::string_view out_of_bounds_value
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto out_of_bounds_binding = out_of_bounds_name == "value_index"
        ? output.find("%value_index = add i64 0, " + std::string {out_of_bounds_value})
        : output.find("define i32 @exercise(i64 %" + std::string {out_of_bounds_name} + ")");
    if (out_of_bounds_name != "value_index") {
        assert(output.find("call i32 @exercise(i64 " + std::string {out_of_bounds_value} + ")") != std::string::npos);
    }
    auto root_storage = output.find("%dynamic_array_receiver_aggregate_tmp");
    auto group_bounds_check = output.find("%aggregate_path_index");
    auto item_bounds_check = output.find("%aggregate_path_index", group_bounds_check + 1);
    auto dynamic_bounds_check = output.find(".groups.element.items.element.values.dynamic_array_index");
    auto trap = std::string::npos;
    if (out_of_bounds_name == "group_index") {
        auto failure_label = output.find("fixed_array.index.out_of_bounds.0:");
        auto success_label = output.find("fixed_array.index.in_bounds.0:");
        trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
        assert(failure_label != std::string::npos);
        assert(success_label != std::string::npos);
    } else if (out_of_bounds_name == "item_index") {
        auto failure_label = output.find("fixed_array.index.out_of_bounds.1:");
        auto success_label = output.find("fixed_array.index.in_bounds.1:");
        trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
        assert(failure_label != std::string::npos);
        assert(success_label != std::string::npos);
    } else {
        auto failure_label = output.find("dynamic_array.aggregate_index.out_of_bounds.2:");
        auto success_label = output.find("dynamic_array.aggregate_index.in_bounds.2:");
        trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
        auto old_element_cleanup = output.find(
            "call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp"
        );
        assert(failure_label != std::string::npos);
        assert(success_label != std::string::npos);
        assert(old_element_cleanup != std::string::npos);
    }
    assert(out_of_bounds_binding != std::string::npos);
    assert(root_storage != std::string::npos);
    assert(group_bounds_check != std::string::npos);
    assert(item_bounds_check != std::string::npos);
    assert(dynamic_bounds_check != std::string::npos);
    assert(trap != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_assignment_outer_out_of_bounds_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 2");
    auto root_storage = output.find("%dynamic_array_receiver_aggregate_tmp");
    auto outer_bounds_check = output.find(".items.dynamic_array_index");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    assert(index_value != std::string::npos);
    assert(root_storage != std::string::npos);
    assert(outer_bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    auto inner_bounds_check = output.find(".box.primary.dynamic_array_index");
    auto replacement_store = output.find("store %record.Payload");
    assert(inner_bounds_check != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_assignment_inner_out_of_bounds_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto item_value = output.find("%item = add i64 0, 1");
    auto outer_bounds_check = output.find(".items.dynamic_array_index");
    auto inner_bounds_check = output.find(".box.primary.dynamic_array_index");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto old_element_cleanup = output.find(
        "call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_aggregate_tmp"
    );
    auto replacement_store = output.find("store %record.Payload");
    assert(item_value != std::string::npos);
    assert(outer_bounds_check != std::string::npos);
    assert(inner_bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(old_element_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_out_of_bounds_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 2");
    auto bounds_check = output.find(".in_bounds = icmp ult i64 %index");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto selected_descriptor = output.find("returned_aggregate_receiver_descriptor");
    auto selected_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    auto root_cleanup = output.find("call void @__orison_owned_cleanup.Bucket(ptr %dynamic_array_receiver_aggregate_tmp");
    assert(index_value != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(selected_descriptor != std::string::npos);
    assert(selected_zero != std::string::npos);
    assert(root_cleanup != std::string::npos);
    assert(output.find("BoxedValues.drop.primary.addr") != std::string::npos);
    assert(output.find("BoxedValues.drop.secondary.addr") != std::string::npos);
    assert(output.find("BoxedValues.drop.secondary.drop.element.addr") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") == std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_out_of_bounds_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 2");
    auto bounds_check = output.find(".in_bounds = icmp ult i64 %index");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto descriptor_load = output.find("returned_aggregate_receiver_descriptor");
    auto named_descriptor_load = output.find("named_dynamic_array_receiver_descriptor");
    auto source_slot_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    assert(index_value != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(named_descriptor_load == std::string::npos);
    assert(source_slot_zero != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_out_of_bounds_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 2");
    auto bounds_check = output.find(".in_bounds = icmp ult i64 %index");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto descriptor_load = output.find("named_dynamic_array_receiver_descriptor");
    auto source_slot_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    assert(index_value != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(source_slot_zero != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_computed_out_of_bounds_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 1");
    auto one_value = output.find("%one = add i64 0, 1");
    auto computed_index = output.find(" = add i64 %index, %one");
    auto bounds_check = output.find(".in_bounds = icmp ult i64");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto descriptor_load = output.find("named_dynamic_array_receiver_descriptor");
    auto source_slot_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    assert(index_value != std::string::npos);
    assert(one_value != std::string::npos);
    assert(computed_index != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(source_slot_zero != std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_Payload_.count__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_out_of_bounds_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 1");
    auto one_value = output.find("%one = add i64 0, 1");
    auto computed_index = output.find(" = add i64 %index, %one");
    auto bounds_check = output.find(".in_bounds = icmp ult i64");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto bucket_field = output.find("getelementptr %record.Bucket");
    auto boxed_field = output.find("getelementptr %record.BoxedValues");
    auto descriptor_load = output.find("named_dynamic_array_receiver_descriptor");
    auto source_slot_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    assert(index_value != std::string::npos);
    assert(one_value != std::string::npos);
    assert(computed_index != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(bucket_field != std::string::npos);
    assert(boxed_field != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(source_slot_zero != std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_Payload_.count__Payload") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_choice_payload_nested_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("switch i32") != std::string::npos);
    assert(output.find("%items.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.BoxedValues") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_multi_payload_choice_nested_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto payload_extract = output.find("extractvalue { i32, { { ptr, i64, i64 }, i32 } } %packet, 1");
    auto items_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }");
    auto marker_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }", items_extract + 1);
    auto count_call = output.find("call i64 @method.DynamicArray_Payload_.count__Payload");
    auto marker_subtract = output.find("sub i32");
    assert(payload_extract != std::string::npos);
    assert(items_extract != std::string::npos);
    assert(marker_extract != std::string::npos);
    assert(count_call != std::string::npos);
    assert(marker_subtract != std::string::npos);
    assert(output.find("%items.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_multi_variant_choice_nested_count_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto switch_ir = output.find("switch i32");
    auto primary_case = output.find("switch.case.0.0");
    auto fallback_case = output.find("switch.case.0.1");
    auto payload_extract = output.find("extractvalue { i32, [32 x i8] } %packet, 1");
    auto payload_spill = output.find("alloca [32 x i8]");
    auto typed_payload_load = output.find("load { { ptr, i64, i64 }, i32 }");
    auto items_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }");
    auto marker_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }", items_extract + 1);
    auto count_call = output.find("call i64 @method.DynamicArray_Payload_.count__Payload");
    auto fallback_payload = output.find("load i32");
    auto merge_phi = output.find("phi i32");
    assert(switch_ir != std::string::npos);
    assert(primary_case != std::string::npos);
    assert(fallback_case != std::string::npos);
    assert(payload_extract != std::string::npos);
    assert(payload_spill != std::string::npos);
    assert(typed_payload_load != std::string::npos);
    assert(items_extract != std::string::npos);
    assert(marker_extract != std::string::npos);
    assert(count_call != std::string::npos);
    assert(fallback_payload != std::string::npos);
    assert(merge_phi != std::string::npos);
    assert(output.find("%items.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
    assert(output.find("switch case ownership mismatch") == std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_multi_payload_choice_nested_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto payload_extract = output.find("extractvalue { i32, { { ptr, i64, i64 }, i32 } } %packet, 1");
    auto items_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }");
    auto marker_extract = output.find("extractvalue { { ptr, i64, i64 }, i32 }", items_extract + 1);
    auto marker_compare = output.find("icmp eq i32");
    assert(payload_extract != std::string::npos);
    assert(items_extract != std::string::npos);
    assert(marker_extract != std::string::npos);
    assert(marker_compare != std::string::npos);
    assert(output.find("%items.addr = alloca { ptr, i64, i64 }") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("getelementptr %record.Bucket") != std::string::npos);
    assert(output.find("getelementptr %record.BoxedValues") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_out_of_bounds_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 1");
    auto one_value = output.find("%one = add i64 0, 1");
    auto computed_index = output.find(" = add i64 %index, %one");
    auto bounds_check = output.find(".in_bounds = icmp ult i64");
    auto trap = output.find("call void @__orison_dynamic_array_bounds_failed()");
    auto bucket_field = output.find("getelementptr %record.Bucket");
    auto boxed_field = output.find("getelementptr %record.BoxedValues");
    auto descriptor_load = output.find("named_dynamic_array_receiver_descriptor");
    auto source_slot_zero = output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp");
    assert(index_value != std::string::npos);
    assert(one_value != std::string::npos);
    assert(computed_index != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(trap != std::string::npos);
    assert(bucket_field != std::string::npos);
    assert(boxed_field != std::string::npos);
    assert(descriptor_load != std::string::npos);
    assert(source_slot_zero != std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_append_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("dynamic_array.receiver_element_path.in_bounds") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(output.find("named_dynamic_array_receiver_descriptor") != std::string::npos);
    assert(output.find("store { ptr, i64, i64 } zeroinitializer, ptr %tmp") != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @method.DynamicArray_Payload_.forward__Payload") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload") != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Bucket(ptr %holder.items.dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %dynamic_array_receiver_tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %holder.items.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_ternary_owned_methods_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("%record.Payload = type { %record.Nested }") != std::string::npos);
    assert(output.find("define void @__orison_owned_cleanup.Payload(ptr %value)") != std::string::npos);
    assert(output.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(output.find(
        "call void @method.DynamicArray_Payload_.append_value__Payload(ptr %values.addr, %record.Payload %tmp"
    ) != std::string::npos);
    assert(output.find(
        "call void @method.DynamicArray_Payload_.replace_first__Payload(ptr %values.addr, %record.Payload %tmp"
    ) != std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %this.dynamic_array_assign") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_receiver_append_scalar_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define void @method.DynamicArray_UInt32_.append_value__UInt32(ptr %this, i32 %value)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_UInt32_.append_value__UInt32(ptr %values.addr, i32 3)") !=
        std::string::npos);
    assert(output.find("%this.dynamic_array_append") != std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_grow") != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_complete_contract_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    assert(output.find("define void @method.DynamicArray_Payload_.append_value__Payload(ptr %this, %record.Payload %value)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.append_value__Payload(ptr %values.addr, %record.Payload %tmp") !=
        std::string::npos);
    assert(output.find("define void @method.DynamicArray_UInt32_.replace_first__UInt32(ptr %this, i32 %value)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_UInt32_.replace_first__UInt32(ptr %values.addr, i32 7)") !=
        std::string::npos);
    assert(output.find("define i64 @method.DynamicArray_UInt32_.count_each__UInt32(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_UInt32_.count_each__UInt32(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("define i32 @method.DynamicArray_UInt32_.first__UInt32(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i32 @method.DynamicArray_UInt32_.first__UInt32(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("%this.dynamic_array_index") != std::string::npos);
    assert(output.find("%this.sequence_for") != std::string::npos);
    assert(output.find("define void @method.DynamicArray_Payload_.replace_first__Payload(ptr %this, %record.Payload %value)") !=
        std::string::npos);
    assert(output.find("call void @method.DynamicArray_Payload_.replace_first__Payload(ptr %values.addr, %record.Payload %tmp") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %this.dynamic_array_assign") !=
        std::string::npos);
    assert(output.find("define i32 @method.DynamicArray_Payload_.first_value__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i32 @method.DynamicArray_Payload_.first_value__Payload(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("%this.dynamic_array_element_path") != std::string::npos);
    assert(output.find("getelementptr %record.Payload, ptr %this.dynamic_array_element_path") !=
        std::string::npos);
    assert(output.find("getelementptr %record.Nested, ptr %tmp") !=
        std::string::npos);
    assert(output.find("define i32 @method.DynamicArray_Payload_.second_byte__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i32 @method.DynamicArray_Payload_.second_byte__Payload(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("getelementptr [2 x i32], ptr %tmp") !=
        std::string::npos);
    assert(output.find("%values.dynamic_array_element_path") != std::string::npos);
    assert(output.find("getelementptr %record.Payload, ptr %values.dynamic_array_element_path") !=
        std::string::npos);
    assert(output.find("define i64 @method.DynamicArray_Payload_.count_each__Payload(ptr %this)") !=
        std::string::npos);
    assert(output.find("call i64 @method.DynamicArray_Payload_.count_each__Payload(ptr %values.addr)") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %values.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_choice_dynamic_array_return_payload_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto function_start = output.find(
        "define { ptr, i64, i64 } @return_switch_payload({ i32, { ptr, i64, i64 } } %buffer)"
    );
    auto payload_phi = output.find("phi { ptr, i64, i64 }", function_start);
    assert(function_start != std::string::npos);
    assert(payload_phi != std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @return_switch_payload({ i32, { ptr, i64, i64 } } %tmp6)") !=
        std::string::npos);
    assert(output.find("call { ptr, i64, i64 } @return_switch_payload({ i32, { ptr, i64, i64 } } %tmp8)") !=
        std::string::npos);
    assert(output.find("%returned.dynamic_array_length") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %returned.dynamic_array_reassign_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %returned.dynamic_array_reassign_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_owned_cleanup.Payload(ptr %returned.dynamic_array_cleanup") !=
        std::string::npos);
    assert(output.find("call void @__orison_dynamic_array_deallocate(ptr %returned.dynamic_array_cleanup") !=
        std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto cleanup = output.find("%holder.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto cleanup = output.find("%holder.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto values_address = output.find("%holder.values.addr");
    auto first_element_address = output.find("%holder.values.element0.reassign.addr");
    auto first_cleanup = output.find("%holder.values.element0.dynamic_array_reassign_cleanup");
    auto second_element_address = output.find("%holder.values.element1.reassign.addr");
    auto second_cleanup = output.find("%holder.values.element1.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store [2 x { ptr, i64, i64 }] %tmp");
    assert(values_address != std::string::npos);
    assert(first_element_address != std::string::npos);
    assert(first_cleanup != std::string::npos);
    assert(second_element_address != std::string::npos);
    assert(second_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_element_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto element_address = output.find("%holder.values.element0.addr");
    auto cleanup = output.find("%holder.values.element0.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(element_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto items_address = output.find("%holder.items.addr");
    auto first_item_address = output.find("%holder.items.element0.reassign.addr");
    auto first_field_address = output.find("%holder.items.element0.values.reassign.addr");
    auto first_cleanup = output.find("%holder.items.element0.values.dynamic_array_reassign_cleanup");
    auto second_item_address = output.find("%holder.items.element1.reassign.addr");
    auto second_field_address = output.find("%holder.items.element1.values.reassign.addr");
    auto second_cleanup = output.find("%holder.items.element1.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store [2 x %record.Item] %tmp");
    assert(items_address != std::string::npos);
    assert(first_item_address != std::string::npos);
    assert(first_field_address != std::string::npos);
    assert(first_cleanup != std::string::npos);
    assert(second_item_address != std::string::npos);
    assert(second_field_address != std::string::npos);
    assert(second_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_record_element_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto element_address = output.find("%holder.items.element0.addr");
    auto field_address = output.find("%holder.items.element0.values.addr");
    auto cleanup = output.find("%holder.items.element0.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(element_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto element_address = output.find("%holder.items.element0.addr");
    auto inner_address = output.find("%holder.items.element0.inner.addr");
    auto field_address = output.find("%holder.items.element0.inner.values.addr");
    auto cleanup = output.find("%holder.items.element0.inner.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(element_address != std::string::npos);
    assert(inner_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_record_sibling_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto element_address = output.find("%holder.items.element0.addr");
    auto inner_address = output.find("%holder.items.element0.inner.addr");
    auto field_address = output.find("%holder.items.element0.inner.spare.addr");
    auto cleanup = output.find("%holder.items.element0.inner.spare.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(element_address != std::string::npos);
    assert(inner_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_computed_index_nested_record_sibling_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto index_value = output.find("%index = add i64 0, 0");
    auto computed_element_address = output.find("getelementptr [2 x %record.Item], ptr %tmp");
    auto field_address = output.find("getelementptr %record.Inner, ptr %tmp");
    auto cleanup = output.find("%holder.items.element.inner.spare.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(index_value != std::string::npos);
    assert(computed_element_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_dynamic_index_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto descriptor = output.find("%items.dynamic_array_index");
    auto bounds_check = output.find(".in_bounds = icmp ult i64 %index", descriptor);
    auto element_address = output.find(".element.addr = getelementptr %record.Item", bounds_check);
    auto field_address = output.find("getelementptr %record.Item, ptr %items.dynamic_array_index", element_address);
    auto cleanup = output.find("%items.element.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(descriptor != std::string::npos);
    assert(bounds_check != std::string::npos);
    assert(element_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto outer_descriptor = output.find("%groups.dynamic_array_index");
    auto outer_bounds = output.find(".in_bounds = icmp ult i64 %group_index", outer_descriptor);
    auto outer_element = output.find(".element.addr = getelementptr %record.Group", outer_bounds);
    auto nested_descriptor = output.find("%groups.element.items.dynamic_array_index", outer_element);
    auto nested_bounds = output.find(".in_bounds = icmp ult i64 %item_index", nested_descriptor);
    auto nested_element = output.find(".element.addr = getelementptr %record.Item", nested_bounds);
    auto field_address = output.find("getelementptr %record.Item, ptr %groups.element.items.dynamic_array_index", nested_element);
    auto cleanup = output.find("%groups.element.items.element.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(outer_descriptor != std::string::npos);
    assert(outer_bounds != std::string::npos);
    assert(outer_element != std::string::npos);
    assert(nested_descriptor != std::string::npos);
    assert(nested_bounds != std::string::npos);
    assert(nested_element != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_sibling_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto outer_descriptor = output.find("%groups.dynamic_array_index");
    auto outer_bounds = output.find(".in_bounds = icmp ult i64 %group_index", outer_descriptor);
    auto outer_element = output.find(".element.addr = getelementptr %record.Group", outer_bounds);
    auto nested_descriptor = output.find("%groups.element.items.dynamic_array_index", outer_element);
    auto nested_bounds = output.find(".in_bounds = icmp ult i64 %item_index", nested_descriptor);
    auto nested_element = output.find(".element.addr = getelementptr %record.Item", nested_bounds);
    auto field_address = output.find(
        "getelementptr %record.Item, ptr %groups.element.items.dynamic_array_index",
        nested_element
    );
    auto cleanup = output.find("%groups.element.items.element.spare.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(outer_descriptor != std::string::npos);
    assert(outer_bounds != std::string::npos);
    assert(outer_element != std::string::npos);
    assert(nested_descriptor != std::string::npos);
    assert(nested_bounds != std::string::npos);
    assert(nested_element != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_multi_field_record_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto outer_descriptor = output.find("%groups.dynamic_array_index");
    auto outer_bounds = output.find(".in_bounds = icmp ult i64 %group_index", outer_descriptor);
    auto outer_element = output.find(".element.addr = getelementptr %record.Group", outer_bounds);
    auto nested_descriptor = output.find("%groups.element.items.dynamic_array_index", outer_element);
    auto nested_bounds = output.find(".in_bounds = icmp ult i64 %item_index", nested_descriptor);
    auto nested_element = output.find(".element.addr = getelementptr %record.Item", nested_bounds);
    auto values_address = output.find("%groups.element.items.element.values.reassign.addr", nested_element);
    auto values_cleanup = output.find("%groups.element.items.element.values.dynamic_array_reassign_cleanup");
    auto spare_address = output.find("%groups.element.items.element.spare.reassign.addr");
    auto spare_cleanup = output.find("%groups.element.items.element.spare.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store %record.Item %tmp");
    assert(outer_descriptor != std::string::npos);
    assert(outer_bounds != std::string::npos);
    assert(outer_element != std::string::npos);
    assert(nested_descriptor != std::string::npos);
    assert(nested_bounds != std::string::npos);
    assert(nested_element != std::string::npos);
    assert(values_address != std::string::npos);
    assert(values_cleanup != std::string::npos);
    assert(spare_address != std::string::npos);
    assert(spare_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_returned_nested_record_field_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto maker_start = output.find("define %record.Outer @make_outer");
    auto maker_end = output.find("define i32 @main", maker_start);
    auto replacement_cleanup = output.find("%outer.inner.values.dynamic_array_reassign_cleanup");
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(maker_start != std::string::npos);
    assert(maker_end != std::string::npos);
    assert(replacement_cleanup != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_returned_fixed_array_record_field_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto maker_start = output.find("define %record.Outer @make_outer");
    auto maker_end = output.find("define i32 @main", maker_start);
    auto replacement_cleanup = output.find("%outer.items.element0.values.dynamic_array_reassign_cleanup");
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(maker_start != std::string::npos);
    assert(maker_end != std::string::npos);
    assert(replacement_cleanup != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_constructor_fixed_array_record_field_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto replacement_cleanup = output.find("%outer.items.element0.values.dynamic_array_reassign_cleanup");
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(main_start != std::string::npos);
    assert(replacement_cleanup != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_constructor_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto replacement_cleanup = output.find("%outer.items.element0.values.dynamic_array_reassign_cleanup");
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(main_start != std::string::npos);
    assert(replacement_cleanup != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_constructor_indexed_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(main_start != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_constructor_indexed_member_path_sibling_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(main_start != std::string::npos);
    assert(outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_cleanup = output.find("%selected.Some.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_nested_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_first_values_cleanup =
        output.find("%selected.Some.items.element0.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_first_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_indexed_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_values_cleanup =
        output.find("%selected.Some.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_indexed_member_path_sibling_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_values_cleanup =
        output.find("%selected.Some.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_nested_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto scalar_payload = output.find(
        "insertvalue { [2 x %record.Inner], i32 } %tmp",
        main_start
    );
    auto selected_first_values_cleanup = output.find(
        "%selected.Ready.items.element0.values.choice_dynamic_array_cleanup.descriptor.extract",
        main_start
    );
    assert(main_start != std::string::npos);
    assert(scalar_payload != std::string::npos);
    assert(selected_first_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_second_nested_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto scalar_payload = output.find(
        "insertvalue { i32, [2 x %record.Inner] } undef, i32 7, 0",
        main_start
    );
    auto selected_first_values_cleanup = output.find(
        "%selected.Ready.items.element0.values.choice_dynamic_array_cleanup.descriptor.extract",
        main_start
    );
    assert(main_start != std::string::npos);
    assert(scalar_payload != std::string::npos);
    assert(selected_first_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_indexed_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto scalar_payload = output.find(
        "insertvalue { %record.Inner, i32 } %tmp",
        main_start
    );
    auto selected_values_cleanup = output.find(
        "%selected.Ready.item.values.choice_dynamic_array_cleanup.descriptor.extract",
        main_start
    );
    assert(main_start != std::string::npos);
    assert(scalar_payload != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_second_indexed_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto scalar_payload = output.find(
        "insertvalue { i32, %record.Inner } undef, i32 7, 0",
        main_start
    );
    auto selected_values_cleanup = output.find(
        "%selected.Ready.item.values.choice_dynamic_array_cleanup.descriptor.extract",
        main_start
    );
    assert(main_start != std::string::npos);
    assert(scalar_payload != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_indexed_member_path_sibling_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_values_cleanup =
        output.find("%selected.Ready.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_payload_second_indexed_member_path_sibling_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_values_cleanup =
        output.find("%selected.Ready.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_variant_nested_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto secondary_constructor_tag = output.find(
        "insertvalue { i32, [2 x %record.Inner] } undef, i32 2, 0",
        main_start
    );
    auto primary_tag_check = output.find(
        "%selected.Primary.items.element0.values.choice_dynamic_array_cleanup",
        main_start
    );
    auto secondary_tag_check = output.find(
        "%selected.Secondary.items.element0.values.choice_dynamic_array_cleanup",
        main_start
    );
    auto secondary_first_values_cleanup = output.find(
        "%selected.Secondary.items.element0.values.choice_dynamic_array_cleanup.descriptor.extract"
    );
    assert(main_start != std::string::npos);
    assert(secondary_constructor_tag != std::string::npos);
    assert(primary_tag_check != std::string::npos);
    assert(secondary_tag_check != std::string::npos);
    assert(secondary_first_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_variant_indexed_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto secondary_constructor_tag = output.find(
        "insertvalue { i32, %record.Inner } undef, i32 2, 0",
        main_start
    );
    auto primary_tag_check =
        output.find("%selected.Primary.item.values.choice_dynamic_array_cleanup", main_start);
    auto secondary_tag_check =
        output.find("%selected.Secondary.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(secondary_constructor_tag != std::string::npos);
    assert(primary_tag_check != std::string::npos);
    assert(secondary_tag_check != std::string::npos);
}

void assert_cli_emit_llvm_choice_constructor_multi_variant_indexed_member_path_sibling_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto selected_values_cleanup =
        output.find("%selected.Secondary.item.values.choice_dynamic_array_cleanup", main_start);
    assert(main_start != std::string::npos);
    assert(selected_values_cleanup != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_constructor_nested_member_path_move_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto main_start = output.find("define i32 @main");
    auto replacement_cleanup = output.find("%outer.items.element0.values.dynamic_array_reassign_cleanup", main_start);
    auto final_outer_drop = output.find("call void @__orison_owned_cleanup.Outer(ptr %outer.addr)");
    assert(main_start != std::string::npos);
    assert(replacement_cleanup != std::string::npos);
    assert(final_outer_drop != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_multi_field_indexed_record_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto items_address = output.find("%holder.items.addr");
    auto first_values_cleanup = output.find("%holder.items.element0.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store [2 x %record.Item] %tmp");
    assert(items_address != std::string::npos);
    assert(first_values_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_multi_field_nested_record_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto inner_address = output.find("%outer.inner.addr");
    auto values_cleanup = output.find("%outer.inner.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store %record.Inner %tmp");
    assert(inner_address != std::string::npos);
    assert(values_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_multi_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto items_address = output.find("%holder.items.addr");
    auto first_values_cleanup = output.find("%holder.items.element0.inner.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store [2 x %record.Item] %tmp");
    assert(items_address != std::string::npos);
    assert(first_values_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_multidimensional_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto grid_address = output.find("%holder.grid.addr");
    auto first_cleanup = output.find("%holder.grid.element0.element0.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store [2 x [2 x %record.Item]] %tmp");
    assert(grid_address != std::string::npos);
    assert(first_cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_computed_multidimensional_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto row_index = output.find("%row = add i64 0, 0");
    auto col_index = output.find("%col = add i64 0, 1");
    auto field_address = output.find("getelementptr %record.Item, ptr %tmp");
    auto cleanup = output.find("%holder.grid.element.element.values.dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(output.find("declare void @__orison_dynamic_array_bounds_failed()") != std::string::npos);
    assert(row_index != std::string::npos);
    assert(col_index != std::string::npos);
    assert(field_address != std::string::npos);
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_mixed_multidimensional_record_field_reassignment_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    std::string const& owner_prefix
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto cleanup = output.find("%" + owner_prefix + ".dynamic_array_reassign_cleanup");
    auto replacement_store = output.find("store { ptr, i64, i64 } %tmp");
    assert(cleanup != std::string::npos);
    assert(replacement_store != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_field_scope_cleanup_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto field_address = output.find("%holder.values.addr");
    auto holder_drop_definition = output.find("define void @__orison_owned_cleanup.Holder(ptr %value)");
    assert(field_address != std::string::npos);
    assert(holder_drop_definition != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_nested_field_scope_cleanup_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto inner_address = output.find("%outer.inner.addr");
    auto field_address = output.find("%outer.inner.values.addr");
    auto inner_drop_definition = output.find("define void @__orison_owned_cleanup.Inner(ptr %value)");
    auto outer_drop_definition = output.find("define void @__orison_owned_cleanup.Outer(ptr %value)");
    assert(inner_address != std::string::npos);
    assert(field_address != std::string::npos);
    assert(inner_drop_definition != std::string::npos);
    assert(outer_drop_definition != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_indexed_field_scope_cleanup_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto items_address = output.find("%outer.items.addr");
    auto first_item_address = output.find("%outer.items.element0.addr");
    auto first_field_address = output.find("%outer.items.element0.values.addr");
    auto second_item_address = output.find("%outer.items.element1.addr");
    auto second_field_address = output.find("%outer.items.element1.values.addr");
    auto item_drop_definition = output.find("define void @__orison_owned_cleanup.Item(ptr %value)");
    auto outer_drop_definition = output.find("define void @__orison_owned_cleanup.Outer(ptr %value)");
    assert(items_address != std::string::npos);
    assert(first_item_address != std::string::npos);
    assert(first_field_address != std::string::npos);
    assert(second_item_address != std::string::npos);
    assert(second_field_address != std::string::npos);
    assert(item_drop_definition != std::string::npos);
    assert(outer_drop_definition != std::string::npos);
}

void assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_scope_cleanup_fixture_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path
) {
    auto command = executable.string() + " --emit-llvm " + path.string();
    auto output = read_command_output(command);
    auto values_address = output.find("%holder.values.addr");
    auto first_element_address = output.find("%holder.values.element0.addr");
    auto second_element_address = output.find("%holder.values.element1.addr");
    auto holder_drop_definition = output.find("define void @__orison_owned_cleanup.Holder(ptr %value)");
    auto holder_value_cleanup = output.find("%Holder.drop.values.drop.walk");
    assert(values_address != std::string::npos);
    assert(first_element_address != std::string::npos);
    assert(second_element_address != std::string::npos);
    assert(holder_drop_definition != std::string::npos);
    assert(holder_value_cleanup != std::string::npos);
}

auto generic_method_lines() -> std::vector<std::string> {
    return {
        "package demo.cli",
        "record Box<T>",
        "    value: T",
        "record Pair<A, B>",
        "    first: A",
        "    second: B",
        "function select_value<T>(value: T) -> UInt32",
        "    return 0 as UInt32",
        "extend UInt32",
        "    function select<T>(this: shared This, value: T) -> UInt32",
        "        return 0 as UInt32",
        "extend Box<T>",
        "    function value(this: shared This) -> T",
        "        return this.value",
        "extend Pair<A, B>",
        "    function first(this: shared This) -> A",
        "        return this.first",
        "function main() -> UInt32",
        "    let seed: UInt32 = 7 as UInt32",
        "    let box: Box<UInt32> = Box(13 as UInt32)",
        "    let pair: Pair<UInt32, UInt64> = Pair(17 as UInt32, 19 as UInt64)",
        "    let nested_box: Box<Pair<UInt32, UInt64>> = Box(pair)",
        "    let selected: UInt32 = select_value(11 as UInt64) + seed.select(9 as UInt64) + box.value()",
        "    let first_value: UInt32 = pair.first()",
        "    let nested_pair: Pair<UInt32, UInt64> = nested_box.value()",
        "    0 as UInt32",
    };
}

auto generic_pair_consumer_lines(
    std::initializer_list<std::string_view> body_lines
) -> std::vector<std::string> {
    std::vector<std::string> lines {
        "package demo.cli",
        "record Header",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record OtherHeader",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record Pair<A, B>",
        "    first: A",
        "    second: B",
        "function consume_pair<T>(left: T, pair: Pair<T, UInt16>) -> UInt16",
        "    return pair.second",
        "function demo() -> UInt16",
    };
    for (auto line : body_lines) {
        lines.emplace_back(line);
    }
    return lines;
}

auto generic_same_consumer_lines(
    std::initializer_list<std::string_view> body_lines
) -> std::vector<std::string> {
    std::vector<std::string> lines {
        "package demo.cli",
        "record Header",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record OtherHeader",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "function same<T>(left: T, right: T) -> UInt16",
        "    return 1",
        "function demo() -> UInt16",
    };
    for (auto line : body_lines) {
        lines.emplace_back(line);
    }
    return lines;
}

auto generic_same_record_lines(
    std::initializer_list<std::string_view> body_lines
) -> std::vector<std::string> {
    std::vector<std::string> lines {
        "package demo.cli",
        "record Header",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record OtherHeader",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record Same<T>",
        "    first: T",
        "    second: T",
        "function demo() -> UInt16",
    };
    for (auto line : body_lines) {
        lines.emplace_back(line);
    }
    return lines;
}

auto generic_same_record_for_lines() -> std::vector<std::string> {
    return {
        "package demo.cli",
        "record Header",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record OtherHeader",
        "    magic: Array<UInt32, 2>",
        "    version: UInt16",
        "record Same<T>",
        "    first: T",
        "    second: T",
        "function demo() -> UInt16",
        "    var total: UInt16 = 0 as UInt16",
        "    for item in [Same(Header([1, 2], 1), OtherHeader([1, 2], 1))]",
        "        total = total + item.first.version",
        "    total",
    };
}

auto underconstrained_generic_record_for_lines() -> std::vector<std::string> {
    return {
        "package demo.cli",
        "record Tag<T>",
        "    code: UInt32",
        "function main() -> UInt32",
        "    var total: UInt32 = 0 as UInt32",
        "    for item in [Tag(7 as UInt32), Tag(9 as UInt32)]",
        "        total = total + item.code",
        "    total",
    };
}

}  // namespace

auto main(int argc, char** argv) -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_driver_generic_cli_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto executable = std::filesystem::current_path().parent_path() / "tools" / "orisonc" / "orisonc";
    auto fixtures = std::filesystem::current_path().parent_path().parent_path() / "tests" / "fixtures";
    auto selected_mode = argc > 1 ? std::string_view {argv[1]} : std::string_view {"all"};
    auto run_mode = [selected_mode](std::string_view mode) {
        return selected_mode == "all" || selected_mode == mode;
    };
    auto run_any_mode = [selected_mode](std::initializer_list<std::string_view> modes) {
        if (selected_mode == "all") {
            return true;
        }
        for (auto mode : modes) {
            if (selected_mode == mode) {
                return true;
            }
        }
        return false;
    };
    auto valid_mode =
        selected_mode == "all" || selected_mode == "core" || selected_mode == "dynamic_array_cleanup_owned_result" ||
        selected_mode == "dynamic_array_cleanup_returned" || selected_mode == "dynamic_array_cleanup_control" ||
        selected_mode == "dynamic_array_cleanup_forwarded" ||
        selected_mode == "dynamic_array_cleanup_returned_final" ||
        selected_mode == "dynamic_array_cleanup_forwarded_computed" ||
        selected_mode == "dynamic_array_cleanup_forwarded_final" ||
        selected_mode == "dynamic_array_cleanup_wrapper" ||
        selected_mode == "dynamic_array_safety_boundaries" ||
        selected_mode == "runtime_indexed_cleanup";
    if (!valid_mode) {
        std::fprintf(stderr, "unknown driver generic CLI smoke mode: %s\n", std::string(selected_mode).c_str());
        return 2;
    }

    if (run_mode("core")) {
    assert_cli_run_fixture_success(executable, fixtures / "unary_plus_run.or");
    assert_cli_run_fixture_success(executable, fixtures / "ordinary_recursion_run.or");
    auto ordinary_recursion_owned_local_path =
        fixtures / "ordinary_recursion_owned_local_run.or";
    assert_cli_run_fixture_success(executable, ordinary_recursion_owned_local_path);
    auto ordinary_recursion_owned_local_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        ordinary_recursion_owned_local_path.string()
    );
    auto ordinary_recursion_function_start = ordinary_recursion_owned_local_ir.find(
        "define i32 @sum_frames"
    );
    auto ordinary_recursion_function_end = ordinary_recursion_owned_local_ir.find(
        "define i32 @main",
        ordinary_recursion_function_start
    );
    assert(ordinary_recursion_function_start != std::string::npos);
    assert(ordinary_recursion_function_end != std::string::npos);
    auto ordinary_recursion_function_ir = ordinary_recursion_owned_local_ir.substr(
        ordinary_recursion_function_start,
        ordinary_recursion_function_end - ordinary_recursion_function_start
    );
    auto base_cleanup = ordinary_recursion_function_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    auto base_return = ordinary_recursion_function_ir.find("ret i32", base_cleanup);
    auto recursive_call = ordinary_recursion_function_ir.find(
        "call i32 @sum_frames",
        base_return
    );
    auto recursive_cleanup = ordinary_recursion_function_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        recursive_call
    );
    auto recursive_return = ordinary_recursion_function_ir.find(
        "ret i32",
        recursive_cleanup
    );
    assert(base_cleanup != std::string::npos);
    assert(base_return != std::string::npos);
    assert(recursive_call != std::string::npos);
    assert(recursive_cleanup != std::string::npos);
    assert(recursive_return != std::string::npos);
    assert(base_cleanup < base_return);
    assert(base_return < recursive_call);
    assert(recursive_call < recursive_cleanup);
    assert(recursive_cleanup < recursive_return);
    assert(
        occurrence_count(
            ordinary_recursion_function_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    auto ordinary_recursion_owned_result_path =
        fixtures / "ordinary_recursion_owned_result_run.or";
    assert_cli_run_fixture_success(executable, ordinary_recursion_owned_result_path);
    auto ordinary_recursion_owned_result_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        ordinary_recursion_owned_result_path.string()
    );
    assert(
        ordinary_recursion_owned_result_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    auto collect_start = ordinary_recursion_owned_result_ir.find(
        "define { ptr, i64, i64 } @collect"
    );
    auto collect_end = ordinary_recursion_owned_result_ir.find(
        "define i32 @main",
        collect_start
    );
    assert(collect_start != std::string::npos);
    assert(collect_end != std::string::npos);
    auto collect_ir = ordinary_recursion_owned_result_ir.substr(
        collect_start,
        collect_end - collect_start
    );
    auto base_result_return = collect_ir.find("ret { ptr, i64, i64 } %tmp2");
    auto owned_result_recursive_call = collect_ir.find(
        "call { ptr, i64, i64 } @collect",
        base_result_return
    );
    auto returned_result_load = collect_ir.find(
        "load { ptr, i64, i64 }, ptr %result.addr",
        owned_result_recursive_call
    );
    auto scratch_cleanup = collect_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %scratch.",
        returned_result_load
    );
    auto recursive_result_return = collect_ir.find(
        "ret { ptr, i64, i64 }",
        scratch_cleanup
    );
    assert(base_result_return != std::string::npos);
    assert(owned_result_recursive_call != std::string::npos);
    assert(returned_result_load != std::string::npos);
    assert(scratch_cleanup != std::string::npos);
    assert(recursive_result_return != std::string::npos);
    assert(base_result_return < owned_result_recursive_call);
    assert(owned_result_recursive_call < returned_result_load);
    assert(returned_result_load < scratch_cleanup);
    assert(scratch_cleanup < recursive_result_return);
    assert(
        occurrence_count(
            collect_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );
    assert(collect_ir.find("%result.dynamic_array_cleanup") == std::string::npos);
    auto inferred_fixed_array_bounds_path =
        fixtures / "inferred_call_result_bounds_run.or";
    assert_cli_run_fixture_success(executable, inferred_fixed_array_bounds_path);
    auto inferred_fixed_array_bounds_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_fixed_array_bounds_path.string()
    );
    assert(
        inferred_fixed_array_bounds_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_bounds_ir.find(
            "call [2 x i32] @make_values()"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_bounds_ir.find(
            "icmp ult i64 %index, 2"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_bounds_ir.find(
            "call void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    auto inferred_view_bounds_path =
        fixtures / "inferred_view_call_result_bounds_run.or";
    assert_cli_run_fixture_success(executable, inferred_view_bounds_path);
    auto inferred_view_bounds_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_view_bounds_path.string()
    );
    assert(
        inferred_view_bounds_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        inferred_view_bounds_ir.find(
            "call { ptr, i64 } @forward_view({ ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        inferred_view_bounds_ir.find(
            "icmp ult i64 %index, %view_index1.length"
        ) != std::string::npos
    );
    assert(
        inferred_view_bounds_ir.find(
            "call void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    auto inferred_fixed_array_assignment_path =
        fixtures / "inferred_fixed_array_call_result_assignment_run.or";
    assert_cli_run_fixture_success(executable, inferred_fixed_array_assignment_path);
    auto inferred_fixed_array_assignment_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_fixed_array_assignment_path.string()
    );
    assert(
        inferred_fixed_array_assignment_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_assignment_ir.find(
            "call [2 x i32] @make_values()"
        ) != std::string::npos
    );
    assert(
        occurrence_count(
            inferred_fixed_array_assignment_ir,
            "icmp ult i64 %index, 2"
        ) == 2
    );
    assert(
        inferred_fixed_array_assignment_ir.find(
            "store i32 17, ptr %tmp2"
        ) != std::string::npos
    );
    assert(
        occurrence_count(
            inferred_fixed_array_assignment_ir,
            "call void @__orison_dynamic_array_bounds_failed()"
        ) == 2
    );
    auto inferred_exclusive_view_assignment_path =
        fixtures / "inferred_exclusive_view_call_result_assignment_run.or";
    assert_cli_run_fixture_success(executable, inferred_exclusive_view_assignment_path);
    auto inferred_exclusive_view_assignment_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_exclusive_view_assignment_path.string()
    );
    assert(
        inferred_exclusive_view_assignment_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_assignment_ir.find(
            "call { ptr, i64 } @forward_view({ ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_assignment_ir.find(
            "br i1 %forwarded.view_assign1.in_bounds, label %view.assign.in_bounds.0, "
            "label %view.assign.out_of_bounds.0"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_assignment_ir.find(
            "store i32 17, ptr %forwarded.view_assign1.element.addr"
        ) != std::string::npos
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "inferred_shared_view_call_result_assignment_rejected.or",
        "assignment target root 'forwarded' has read-only shared access"
    );
    auto inferred_fixed_array_compound_assignment_path =
        fixtures / "inferred_fixed_array_call_result_compound_assignment_run.or";
    assert_cli_run_fixture_success(executable, inferred_fixed_array_compound_assignment_path);
    auto inferred_fixed_array_compound_assignment_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_fixed_array_compound_assignment_path.string()
    );
    assert(
        inferred_fixed_array_compound_assignment_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        occurrence_count(
            inferred_fixed_array_compound_assignment_ir,
            "icmp ult i64 %index, 2"
        ) == 2
    );
    assert(
        inferred_fixed_array_compound_assignment_ir.find(
            "load i32, ptr %tmp2"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_compound_assignment_ir.find(
            "add i32 %tmp3, 4"
        ) != std::string::npos
    );
    assert(
        inferred_fixed_array_compound_assignment_ir.find(
            "store i32 %tmp4, ptr %tmp2"
        ) != std::string::npos
    );
    auto inferred_exclusive_view_compound_assignment_path =
        fixtures / "inferred_exclusive_view_call_result_compound_assignment_run.or";
    assert_cli_run_fixture_success(executable, inferred_exclusive_view_compound_assignment_path);
    auto inferred_exclusive_view_compound_assignment_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        inferred_exclusive_view_compound_assignment_path.string()
    );
    assert(
        inferred_exclusive_view_compound_assignment_ir.find(
            "call { ptr, i64 } @forward_view({ ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_compound_assignment_ir.find(
            "br i1 %forwarded.view_assign1.in_bounds, label %view.assign.in_bounds.0, "
            "label %view.assign.out_of_bounds.0"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_compound_assignment_ir.find(
            "load i32, ptr %forwarded.view_assign1.element.addr"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_compound_assignment_ir.find(
            "add i32 %tmp2, 4"
        ) != std::string::npos
    );
    assert(
        inferred_exclusive_view_compound_assignment_ir.find(
            "store i32 %tmp3, ptr %forwarded.view_assign1.element.addr"
        ) != std::string::npos
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "inferred_shared_view_call_result_compound_assignment_rejected.or",
        "assignment target root 'forwarded' has read-only shared access"
    );
    auto mutual_recursion_path = fixtures / "mutual_recursion_run.or";
    assert_cli_run_fixture_success(executable, mutual_recursion_path);
    auto mutual_recursion_ir = read_command_output(
        executable.string() + " --emit-llvm " + mutual_recursion_path.string()
    );
    auto is_even_start = mutual_recursion_ir.find("define i1 @is_even");
    auto is_odd_start = mutual_recursion_ir.find("define i1 @is_odd", is_even_start);
    auto mutual_recursion_main_start = mutual_recursion_ir.find(
        "define i32 @main",
        is_odd_start
    );
    assert(is_even_start != std::string::npos);
    assert(is_odd_start != std::string::npos);
    assert(mutual_recursion_main_start != std::string::npos);
    auto is_even_ir = mutual_recursion_ir.substr(
        is_even_start,
        is_odd_start - is_even_start
    );
    auto is_odd_ir = mutual_recursion_ir.substr(
        is_odd_start,
        mutual_recursion_main_start - is_odd_start
    );
    assert(is_even_ir.find("call i1 @is_odd(i32 %tmp1)") != std::string::npos);
    assert(is_odd_ir.find("call i1 @is_even(i32 %tmp1)") != std::string::npos);
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_generic_function_dependent_argument_type.or",
        generic_pair_consumer_lines(
            {"    return consume_pair(Header([1, 2], 1), Pair(OtherHeader([1, 2], 1), 1 as UInt16))"}
        ),
        "function argument 'pair' type 'Pair<OtherHeader, UInt16>' does not match declared type 'Pair<Header, UInt16>'"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_generic_repeated_binding_argument_type.or",
        generic_same_consumer_lines({"    return same(Header([1, 2], 1), OtherHeader([1, 2], 1))"}),
        "function argument 'right' type 'OtherHeader' does not match declared type 'Header'"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_generic_record_repeated_field_type.or",
        generic_same_record_lines(
            {
                "    let same = Same(Header([1, 2], 1), OtherHeader([1, 2], 1))",
                "    return same.first.version",
            }
        ),
        "record constructor field 'second' type 'OtherHeader' does not match expected field type 'Header'"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_generic_record_array_literal_for_repeated_field_type.or",
        generic_same_record_for_lines(),
        "record constructor field 'second' type 'OtherHeader' does not match expected field type 'Header'"
    );
    assert_cli_emit_llvm_failure(
        executable,
        smoke_temp_root / "orison_cli_underconstrained_generic_record_array_literal_for_emit.or",
        underconstrained_generic_record_for_lines(),
        "generic parameter 'T' cannot be inferred for record 'Tag'"
    );
    auto constrained_generic_path = smoke_temp_root / "orison_cli_constrained_generic.or";
    write_lines(
        constrained_generic_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "function identity<T>(value: T) -> T",
            "where T: Ordered",
            "    return value",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let copied: Value = identity(value)",
            "    copied.number - 7 as UInt32",
        }
    );
    auto constrained_generic_ir = read_command_output(
        executable.string() + " --emit-llvm " + constrained_generic_path.string()
    );
    assert(
        constrained_generic_ir.find("define %record.Value @identity__Value(%record.Value %value)") !=
        std::string::npos
    );
    assert(
        constrained_generic_ir.find("call %record.Value @identity__Value(%record.Value %tmp") !=
        std::string::npos
    );
    assert_cli_run_fixture_success(executable, constrained_generic_path);

    auto missing_constraint_path = smoke_temp_root / "orison_cli_constrained_generic_missing_implementation.or";
    write_lines(
        missing_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "function identity<T>(value: T) -> T",
            "where T: Ordered",
            "    return value",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let copied: Value = identity(value)",
            "    copied.number",
        }
    );
    auto missing_constraint_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + missing_constraint_path.string()
    );
    assert(
        missing_constraint_output.find(
            "generic function 'identity' type argument 'Value' for 'T' does not satisfy constraint 'Ordered'"
        ) != std::string::npos
    );
    assert(missing_constraint_output.find("define ") == std::string::npos);

    auto nonconforming_constraint_path =
        smoke_temp_root / "orison_cli_constrained_generic_nonconforming_implementation.or";
    write_lines(
        nonconforming_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt64",
            "        return this.number as UInt64",
            "function identity<T>(value: T) -> T",
            "where T: Ordered",
            "    return value",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let copied: Value = identity(value)",
            "    copied.number",
        }
    );
    auto nonconforming_constraint_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + nonconforming_constraint_path.string()
    );
    assert(
        nonconforming_constraint_output.find(
            "implementation method 'Ordered for Value.rank' does not match the interface signature"
        ) != std::string::npos
    );
    assert(nonconforming_constraint_output.find("define ") == std::string::npos);

    auto parameterized_constraint_path = smoke_temp_root / "orison_cli_parameterized_constraint.or";
    write_lines(
        parameterized_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "record Box<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> T",
            "        return this.item",
            "function preserve<C, T>(container: C, item: T) -> C",
            "where C: Contains<T>",
            "    return container",
            "function main() -> UInt32",
            "    let box: Box<UInt32> = Box(7 as UInt32)",
            "    let preserved: Box<UInt32> = preserve(box, 9 as UInt32)",
            "    preserved.item - 7 as UInt32",
        }
    );
    auto parameterized_constraint_ir = read_command_output(
        executable.string() + " --emit-llvm " + parameterized_constraint_path.string()
    );
    assert(
        parameterized_constraint_ir.find(
            "define %record.Box_UInt32_ @preserve__Box_UInt32___UInt32(%record.Box_UInt32_ %container, i32 %item)"
        ) != std::string::npos
    );
    assert(
        parameterized_constraint_ir.find(
            "call %record.Box_UInt32_ @preserve__Box_UInt32___UInt32(%record.Box_UInt32_ %tmp"
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, parameterized_constraint_path);

    auto parameterized_constraint_mismatch_path =
        smoke_temp_root / "orison_cli_parameterized_constraint_mismatch.or";
    write_lines(
        parameterized_constraint_mismatch_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "record Box<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> T",
            "        return this.item",
            "function preserve<C, T>(container: C, item: T) -> C",
            "where C: Contains<T>",
            "    return container",
            "function main() -> UInt32",
            "    let box: Box<UInt32> = Box(7 as UInt32)",
            "    let preserved: Box<UInt32> = preserve(box, 9 as UInt64)",
            "    preserved.item",
        }
    );
    auto parameterized_constraint_mismatch_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + parameterized_constraint_mismatch_path.string()
    );
    assert(
        parameterized_constraint_mismatch_output.find(
            "generic function 'preserve' type argument 'Box<UInt32>' for 'C' does not satisfy constraint 'Contains<UInt64>'"
        ) != std::string::npos
    );
    assert(parameterized_constraint_mismatch_output.find("define ") == std::string::npos);

    auto nonconforming_parameterized_constraint_path =
        smoke_temp_root / "orison_cli_parameterized_constraint_nonconforming_implementation.or";
    write_lines(
        nonconforming_parameterized_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "record Box<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> UInt32",
            "        return 0 as UInt32",
            "function preserve<C, T>(container: C, item: T) -> C",
            "where C: Contains<T>",
            "    return container",
            "function main() -> UInt32",
            "    let box: Box<UInt32> = Box(7 as UInt32)",
            "    let preserved: Box<UInt32> = preserve(box, 9 as UInt32)",
            "    preserved.item",
        }
    );
    auto nonconforming_parameterized_constraint_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + nonconforming_parameterized_constraint_path.string()
    );
    assert(
        nonconforming_parameterized_constraint_output.find(
            "implementation method 'Contains<T> for Box<T>.value' does not match the interface signature"
        ) != std::string::npos
    );
    assert(nonconforming_parameterized_constraint_output.find("define ") == std::string::npos);

    auto constrained_generic_method_path = smoke_temp_root / "orison_cli_constrained_generic_method.or";
    write_lines(
        constrained_generic_method_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "extend UInt32",
            "    function choose<T>(this: shared This, candidate: T) -> T",
            "    where T: Ordered",
            "        return candidate",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let chosen: Value = (0 as UInt32).choose(value)",
            "    chosen.number - 7 as UInt32",
        }
    );
    auto constrained_generic_method_ir = read_command_output(
        executable.string() + " --emit-llvm " + constrained_generic_method_path.string()
    );
    assert(
        constrained_generic_method_ir.find(
            "define %record.Value @method.UInt32.choose__Value(i32 %this, %record.Value %candidate)"
        ) != std::string::npos
    );
    assert(
        constrained_generic_method_ir.find(
            "call %record.Value @method.UInt32.choose__Value(i32 0, %record.Value %tmp"
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, constrained_generic_method_path);

    auto constrained_generic_method_missing_implementation_path =
        smoke_temp_root / "orison_cli_constrained_generic_method_missing_implementation.or";
    write_lines(
        constrained_generic_method_missing_implementation_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "extend UInt32",
            "    function choose<T>(this: shared This, candidate: T) -> T",
            "    where T: Ordered",
            "        return candidate",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let chosen: Value = (0 as UInt32).choose(value)",
            "    chosen.number",
        }
    );
    auto constrained_generic_method_missing_implementation_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + constrained_generic_method_missing_implementation_path.string()
    );
    assert(
        constrained_generic_method_missing_implementation_output.find(
            "generic method 'choose' type argument 'Value' for 'T' does not satisfy constraint 'Ordered'"
        ) != std::string::npos
    );
    assert(constrained_generic_method_missing_implementation_output.find("define ") == std::string::npos);

    auto conjunctive_constraint_path = smoke_temp_root / "orison_cli_conjunctive_constraint.or";
    write_lines(
        conjunctive_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Identified",
            "    function identifier(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "implements Identified for Value",
            "    function identifier(this: shared This) -> UInt32",
            "        return this.number",
            "function retain<T>(value: T) -> T",
            "where T: Ordered + Identified",
            "    return value",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let retained: Value = retain(value)",
            "    retained.number - 7 as UInt32",
        }
    );
    auto conjunctive_constraint_ir = read_command_output(
        executable.string() + " --emit-llvm " + conjunctive_constraint_path.string()
    );
    assert(
        conjunctive_constraint_ir.find("define %record.Value @retain__Value(%record.Value %value)") !=
        std::string::npos
    );
    assert(
        conjunctive_constraint_ir.find("call %record.Value @retain__Value(%record.Value %tmp") !=
        std::string::npos
    );
    assert_cli_run_fixture_success(executable, conjunctive_constraint_path);

    auto conjunctive_constraint_partial_path =
        smoke_temp_root / "orison_cli_conjunctive_constraint_partial_implementation.or";
    write_lines(
        conjunctive_constraint_partial_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Identified",
            "    function identifier(this: shared This) -> UInt32",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "function retain<T>(value: T) -> T",
            "where T: Ordered + Identified",
            "    return value",
            "function main() -> UInt32",
            "    let value: Value = Value(7 as UInt32)",
            "    let retained: Value = retain(value)",
            "    retained.number",
        }
    );
    auto conjunctive_constraint_partial_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + conjunctive_constraint_partial_path.string()
    );
    assert(
        conjunctive_constraint_partial_output.find(
            "generic function 'retain' type argument 'Value' for 'T' does not satisfy constraint 'Identified'"
        ) != std::string::npos
    );
    assert(
        conjunctive_constraint_partial_output.find(
            "generic function 'retain' type argument 'Value' for 'T' does not satisfy constraint 'Ordered'"
        ) == std::string::npos
    );
    assert(conjunctive_constraint_partial_output.find("define ") == std::string::npos);

    auto independent_constraints_path = smoke_temp_root / "orison_cli_independent_constraints.or";
    write_lines(
        independent_constraints_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Identified",
            "    function identifier(this: shared This) -> UInt32",
            "record Left",
            "    number: UInt32",
            "record Right",
            "    number: UInt32",
            "implements Ordered for Left",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "implements Identified for Right",
            "    function identifier(this: shared This) -> UInt32",
            "        return this.number",
            "function select_left<A, B>(left: A, right: B) -> A",
            "where A: Ordered, B: Identified",
            "    return left",
            "function main() -> UInt32",
            "    let left: Left = Left(7 as UInt32)",
            "    let right: Right = Right(9 as UInt32)",
            "    let selected: Left = select_left(left, right)",
            "    selected.number - 7 as UInt32",
        }
    );
    auto independent_constraints_ir = read_command_output(
        executable.string() + " --emit-llvm " + independent_constraints_path.string()
    );
    assert(
        independent_constraints_ir.find(
            "define %record.Left @select_left__Left__Right(%record.Left %left, %record.Right %right)"
        ) != std::string::npos
    );
    assert(
        independent_constraints_ir.find(
            "call %record.Left @select_left__Left__Right(%record.Left %tmp"
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, independent_constraints_path);

    auto independent_constraints_partial_path =
        smoke_temp_root / "orison_cli_independent_constraints_partial_implementation.or";
    write_lines(
        independent_constraints_partial_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Identified",
            "    function identifier(this: shared This) -> UInt32",
            "record Left",
            "    number: UInt32",
            "record Right",
            "    number: UInt32",
            "implements Ordered for Left",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "function select_left<A, B>(left: A, right: B) -> A",
            "where A: Ordered, B: Identified",
            "    return left",
            "function main() -> UInt32",
            "    let left: Left = Left(7 as UInt32)",
            "    let right: Right = Right(9 as UInt32)",
            "    let selected: Left = select_left(left, right)",
            "    selected.number",
        }
    );
    auto independent_constraints_partial_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + independent_constraints_partial_path.string()
    );
    assert(
        independent_constraints_partial_output.find(
            "generic function 'select_left' type argument 'Right' for 'B' does not satisfy constraint 'Identified'"
        ) != std::string::npos
    );
    assert(
        independent_constraints_partial_output.find(
            "generic function 'select_left' type argument 'Left' for 'A' does not satisfy constraint 'Ordered'"
        ) == std::string::npos
    );
    assert(independent_constraints_partial_output.find("define ") == std::string::npos);

    auto constrained_generic_interface_method_path =
        smoke_temp_root / "orison_cli_constrained_generic_interface_method.or";
    write_lines(
        constrained_generic_interface_method_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Ordered",
            "record Box<T>",
            "    value: T",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "implements Mapper<UInt32> for Box<UInt32>",
            "    function map<V>(this: shared This, value: V, fallback: UInt32) -> V",
            "    where V: Ordered",
            "        return value",
            "function main() -> UInt32",
            "    let box: Box<UInt32> = Box(1 as UInt32)",
            "    let value: Value = Value(7 as UInt32)",
            "    let mapped: Value = box.map(value, 0 as UInt32)",
            "    mapped.number - 7 as UInt32",
        }
    );
    auto constrained_generic_interface_method_ir = read_command_output(
        executable.string() + " --emit-llvm " + constrained_generic_interface_method_path.string()
    );
    assert(
        constrained_generic_interface_method_ir.find(
            "define %record.Value @method.Box_UInt32_.map__Value("
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_ir.find(
            "call %record.Value @method.Box_UInt32_.map__Value("
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, constrained_generic_interface_method_path);

    auto constrained_generic_interface_method_missing_implementation_path =
        smoke_temp_root / "orison_cli_constrained_generic_interface_method_missing_implementation.or";
    write_lines(
        constrained_generic_interface_method_missing_implementation_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Ordered",
            "record Box<T>",
            "    value: T",
            "record Value",
            "    number: UInt32",
            "implements Mapper<UInt32> for Box<UInt32>",
            "    function map<V>(this: shared This, value: V, fallback: UInt32) -> V",
            "    where V: Ordered",
            "        return value",
            "function main() -> UInt32",
            "    let box: Box<UInt32> = Box(1 as UInt32)",
            "    let value: Value = Value(7 as UInt32)",
            "    let mapped: Value = box.map(value, 0 as UInt32)",
            "    mapped.number",
        }
    );
    auto constrained_generic_interface_method_missing_implementation_output = read_failing_command_output(
        executable.string() + " --emit-llvm " +
        constrained_generic_interface_method_missing_implementation_path.string()
    );
    assert(
        constrained_generic_interface_method_missing_implementation_output.find(
            "generic method 'map' type argument 'Value' for 'V' does not satisfy constraint 'Ordered'"
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_missing_implementation_output.find("define ") == std::string::npos
    );

    auto constrained_generic_interface_method_receiver_path =
        smoke_temp_root / "orison_cli_constrained_generic_interface_method_receiver.or";
    write_lines(
        constrained_generic_interface_method_receiver_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Ordered",
            "record Box<T>",
            "    value: T",
            "record Value",
            "    number: UInt32",
            "implements Ordered for Value",
            "    function rank(this: shared This) -> UInt32",
            "        return this.number",
            "implements Mapper<T> for Box<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Ordered",
            "        return value",
            "function main() -> UInt32",
            "    let narrow_box: Box<UInt32> = Box(1 as UInt32)",
            "    let wide_box: Box<UInt64> = Box(2 as UInt64)",
            "    let narrow_value: Value = Value(7 as UInt32)",
            "    let wide_value: Value = Value(9 as UInt32)",
            "    let narrow_mapped: Value = narrow_box.map(narrow_value, 0 as UInt32)",
            "    let wide_mapped: Value = wide_box.map(wide_value, 0 as UInt64)",
            "    narrow_mapped.number + wide_mapped.number - 16 as UInt32",
        }
    );
    auto constrained_generic_interface_method_receiver_ir = read_command_output(
        executable.string() + " --emit-llvm " + constrained_generic_interface_method_receiver_path.string()
    );
    assert(
        constrained_generic_interface_method_receiver_ir.find(
            "define %record.Value @method.Box_UInt32_.map__Value__UInt32("
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_receiver_ir.find(
            "define %record.Value @method.Box_UInt64_.map__Value__UInt64("
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_receiver_ir.find(
            "call %record.Value @method.Box_UInt32_.map__Value__UInt32("
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_receiver_ir.find(
            "call %record.Value @method.Box_UInt64_.map__Value__UInt64("
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, constrained_generic_interface_method_receiver_path);

    auto constrained_generic_interface_method_receiver_missing_implementation_path =
        smoke_temp_root / "orison_cli_constrained_generic_interface_method_receiver_missing_implementation.or";
    write_lines(
        constrained_generic_interface_method_receiver_missing_implementation_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "    function rank(this: shared This) -> UInt32",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Ordered",
            "record Box<T>",
            "    value: T",
            "record Value",
            "    number: UInt32",
            "implements Mapper<T> for Box<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Ordered",
            "        return value",
            "function main() -> UInt32",
            "    let box: Box<UInt64> = Box(2 as UInt64)",
            "    let value: Value = Value(9 as UInt32)",
            "    let mapped: Value = box.map(value, 0 as UInt64)",
            "    mapped.number",
        }
    );
    auto constrained_generic_interface_method_receiver_missing_implementation_output = read_failing_command_output(
        executable.string() + " --emit-llvm " +
        constrained_generic_interface_method_receiver_missing_implementation_path.string()
    );
    assert(
        constrained_generic_interface_method_receiver_missing_implementation_output.find(
            "generic method 'map' type argument 'Value' for 'V' does not satisfy constraint 'Ordered'"
        ) != std::string::npos
    );
    assert(
        constrained_generic_interface_method_receiver_missing_implementation_output.find("define ") ==
        std::string::npos
    );

    auto receiver_dependent_interface_method_constraint_path =
        smoke_temp_root / "orison_cli_receiver_dependent_interface_method_constraint.or";
    write_lines(
        receiver_dependent_interface_method_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Contains<T>",
            "record Box<T>",
            "    item: T",
            "record Holder<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> T",
            "        return this.item",
            "implements Mapper<T> for Holder<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Contains<T>",
            "        return value",
            "function main() -> UInt32",
            "    let holder: Holder<UInt32> = Holder(1 as UInt32)",
            "    let box: Box<UInt32> = Box(7 as UInt32)",
            "    let mapped: Box<UInt32> = holder.map(box, 0 as UInt32)",
            "    mapped.item - 7 as UInt32",
        }
    );
    auto receiver_dependent_interface_method_constraint_ir = read_command_output(
        executable.string() + " --emit-llvm " + receiver_dependent_interface_method_constraint_path.string()
    );
    assert(
        receiver_dependent_interface_method_constraint_ir.find(
            "define %record.Box_UInt32_ @method.Holder_UInt32_.map__Box_UInt32___UInt32("
        ) != std::string::npos
    );
    assert(
        receiver_dependent_interface_method_constraint_ir.find(
            "call %record.Box_UInt32_ @method.Holder_UInt32_.map__Box_UInt32___UInt32("
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, receiver_dependent_interface_method_constraint_path);

    auto receiver_dependent_interface_method_constraint_mismatch_path =
        smoke_temp_root / "orison_cli_receiver_dependent_interface_method_constraint_mismatch.or";
    write_lines(
        receiver_dependent_interface_method_constraint_mismatch_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Contains<T>",
            "record Box<T>",
            "    item: T",
            "record Holder<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> T",
            "        return this.item",
            "implements Mapper<T> for Holder<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Contains<T>",
            "        return value",
            "function main() -> UInt64",
            "    let holder: Holder<UInt32> = Holder(1 as UInt32)",
            "    let box: Box<UInt64> = Box(7 as UInt64)",
            "    let mapped: Box<UInt64> = holder.map(box, 0 as UInt32)",
            "    mapped.item",
        }
    );
    auto receiver_dependent_interface_method_constraint_mismatch_output = read_failing_command_output(
        executable.string() + " --emit-llvm " +
        receiver_dependent_interface_method_constraint_mismatch_path.string()
    );
    assert(
        receiver_dependent_interface_method_constraint_mismatch_output.find(
            "generic method 'map' type argument 'Box<UInt64>' for 'V' does not satisfy constraint "
            "'Contains<UInt32>'"
        ) != std::string::npos
    );
    assert(
        receiver_dependent_interface_method_constraint_mismatch_output.find("define ") == std::string::npos
    );

    auto receiver_dependent_interface_method_contract_mismatch_path =
        smoke_temp_root / "orison_cli_receiver_dependent_interface_method_contract_mismatch.or";
    write_lines(
        receiver_dependent_interface_method_contract_mismatch_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Contains<T>",
            "record Holder<T>",
            "    item: T",
            "implements Mapper<T> for Holder<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Contains<UInt64>",
            "        return value",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto receiver_dependent_interface_method_contract_mismatch_output = read_failing_command_output(
        executable.string() + " --emit-llvm " +
        receiver_dependent_interface_method_contract_mismatch_path.string()
    );
    assert(
        receiver_dependent_interface_method_contract_mismatch_output.find(
            "implementation method 'Mapper<T> for Holder<T>.map' does not match the interface signature"
        ) != std::string::npos
    );
    assert(
        receiver_dependent_interface_method_contract_mismatch_output.find("define ") == std::string::npos
    );

    auto inferred_constrained_interface_method_result_path =
        smoke_temp_root / "orison_cli_inferred_constrained_interface_method_result.or";
    write_lines(
        inferred_constrained_interface_method_result_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "    function value(this: shared This) -> T",
            "interface Mapper<T>",
            "    function map<U>(this: shared This, value: U, fallback: T) -> U",
            "    where U: Contains<T>",
            "record Box<T>",
            "    item: T",
            "record Holder<T>",
            "    item: T",
            "implements Contains<T> for Box<T>",
            "    function value(this: shared This) -> T",
            "        return this.item",
            "implements Mapper<T> for Holder<T>",
            "    function map<V>(this: shared This, value: V, fallback: T) -> V",
            "    where V: Contains<T>",
            "        return value",
            "function preserve<C, T>(container: C, item: T) -> C",
            "where C: Contains<T>",
            "    return container",
            "function main() -> UInt32",
            "    let holder: Holder<UInt32> = Holder(1 as UInt32)",
            "    let box: Box<UInt32> = Box(7 as UInt32)",
            "    let mapped = holder.map(box, 0 as UInt32)",
            "    let preserved = preserve(mapped, 9 as UInt32)",
            "    preserved.item - 7 as UInt32",
        }
    );
    auto inferred_constrained_interface_method_result_ir = read_command_output(
        executable.string() + " --emit-llvm " + inferred_constrained_interface_method_result_path.string()
    );
    assert(
        inferred_constrained_interface_method_result_ir.find(
            "call %record.Box_UInt32_ @method.Holder_UInt32_.map__Box_UInt32___UInt32("
        ) != std::string::npos
    );
    assert(
        inferred_constrained_interface_method_result_ir.find(
            "define %record.Box_UInt32_ @preserve__Box_UInt32___UInt32("
        ) != std::string::npos
    );
    assert(
        inferred_constrained_interface_method_result_ir.find(
            "call %record.Box_UInt32_ @preserve__Box_UInt32___UInt32("
        ) != std::string::npos
    );
    assert_cli_run_fixture_success(executable, inferred_constrained_interface_method_result_path);

    auto unknown_interface_method_constraint_path =
        smoke_temp_root / "orison_cli_unknown_interface_method_constraint.or";
    write_lines(
        unknown_interface_method_constraint_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Mapper",
            "    function map<T>(this: shared This, value: T) -> T",
            "    where T: Missing",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto unknown_interface_method_constraint_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + unknown_interface_method_constraint_path.string()
    );
    assert(
        unknown_interface_method_constraint_output.find(
            "interface method 'Mapper.map' where constraint 'T' requirement 'Missing' refers to unknown interface "
            "'Missing'"
        ) != std::string::npos
    );
    assert(unknown_interface_method_constraint_output.find("define ") == std::string::npos);

    auto unknown_interface_method_constraint_subject_path =
        smoke_temp_root / "orison_cli_unknown_interface_method_constraint_subject.or";
    write_lines(
        unknown_interface_method_constraint_subject_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Ordered",
            "interface Mapper",
            "    function map<T>(this: shared This, value: T) -> T",
            "    where Missing: Ordered",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto unknown_interface_method_constraint_subject_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + unknown_interface_method_constraint_subject_path.string()
    );
    assert(
        unknown_interface_method_constraint_subject_output.find(
            "interface method 'Mapper.map' where constraint subject 'Missing' is not a generic parameter in scope"
        ) != std::string::npos
    );
    assert(unknown_interface_method_constraint_subject_output.find("define ") == std::string::npos);

    auto unknown_interface_method_constraint_type_argument_path =
        smoke_temp_root / "orison_cli_unknown_interface_method_constraint_type_argument.or";
    write_lines(
        unknown_interface_method_constraint_type_argument_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "interface Mapper",
            "    function map<T>(this: shared This, value: T) -> T",
            "    where T: Contains<Box<Missing>>",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto unknown_interface_method_constraint_type_argument_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + unknown_interface_method_constraint_type_argument_path.string()
    );
    assert(
        unknown_interface_method_constraint_type_argument_output.find(
            "interface method 'Mapper.map' where constraint 'T' requirement 'Contains<Box<Missing>>' refers to "
            "unknown type argument 'Missing'"
        ) != std::string::npos
    );
    assert(unknown_interface_method_constraint_type_argument_output.find("define ") == std::string::npos);

    auto interface_method_constraint_type_argument_arity_path =
        smoke_temp_root / "orison_cli_interface_method_constraint_type_argument_arity.or";
    write_lines(
        interface_method_constraint_type_argument_arity_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "interface Mapper",
            "    function map<T>(this: shared This, value: T) -> T",
            "    where T: Contains<Outcome<T>>",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto interface_method_constraint_type_argument_arity_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + interface_method_constraint_type_argument_arity_path.string()
    );
    assert(
        interface_method_constraint_type_argument_arity_output.find(
            "interface method 'Mapper.map' where constraint 'T' requirement 'Contains<Outcome<T>>' type argument "
            "'Outcome<T>' supplies 1 type argument; type 'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(interface_method_constraint_type_argument_arity_output.find("define ") == std::string::npos);

    auto interface_method_constraint_array_size_role_path =
        smoke_temp_root / "orison_cli_interface_method_constraint_array_size_role.or";
    write_lines(
        interface_method_constraint_array_size_role_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "interface Mapper",
            "    function map<T>(this: shared This, value: T) -> T",
            "    where T: Contains<Array<UInt32, T>>",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto interface_method_constraint_array_size_role_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + interface_method_constraint_array_size_role_path.string()
    );
    assert(
        interface_method_constraint_array_size_role_output.find(
            "interface method 'Mapper.map' where constraint 'T' requirement 'Contains<Array<UInt32, T>>' type "
            "argument 'Array<UInt32, T>' requires an integer size as its second argument"
        ) != std::string::npos
    );
    assert(interface_method_constraint_array_size_role_output.find("define ") == std::string::npos);

    auto interface_method_generic_shadowing_path =
        smoke_temp_root / "orison_cli_interface_method_generic_shadowing.or";
    write_lines(
        interface_method_generic_shadowing_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Mapper<T>",
            "    function map<T>(this: shared This, value: T) -> T",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto interface_method_generic_shadowing_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + interface_method_generic_shadowing_path.string()
    );
    assert(
        interface_method_generic_shadowing_output.find(
            "interface method 'Mapper.map' generic parameter 'T' shadows enclosing interface generic parameter"
        ) != std::string::npos
    );
    assert(interface_method_generic_shadowing_output.find("define ") == std::string::npos);

    auto interface_method_signature_type_arity_path =
        smoke_temp_root / "orison_cli_interface_method_signature_type_arity.or";
    write_lines(
        interface_method_signature_type_arity_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Reader",
            "    function read(this: shared This) -> Outcome<UInt32>",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto interface_method_signature_type_arity_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + interface_method_signature_type_arity_path.string()
    );
    assert(
        interface_method_signature_type_arity_output.find(
            "interface method 'Reader.read' return type 'Outcome<UInt32>' supplies 1 type argument; type 'Outcome' "
            "requires 2"
        ) != std::string::npos
    );
    assert(interface_method_signature_type_arity_output.find("define ") == std::string::npos);

    auto aggregate_member_signature_type_arity_path =
        smoke_temp_root / "orison_cli_aggregate_member_signature_type_arity.or";
    write_lines(
        aggregate_member_signature_type_arity_path,
        std::vector<std::string> {
            "package demo.generics",
            "choice Task<T>",
            "    Remote(done: Outcome<T>)",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto aggregate_member_signature_type_arity_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + aggregate_member_signature_type_arity_path.string()
    );
    assert(
        aggregate_member_signature_type_arity_output.find(
            "choice 'Task' variant 'Remote' payload 'done' type 'Outcome<T>' supplies 1 type argument; type "
            "'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(aggregate_member_signature_type_arity_output.find("define ") == std::string::npos);

    auto alias_and_constant_signature_type_path =
        smoke_temp_root / "orison_cli_alias_and_constant_signature_type.or";
    write_lines(
        alias_and_constant_signature_type_path,
        std::vector<std::string> {
            "package demo.generics",
            "type Port = Outcome<UInt16>",
            "const MAGIC: Array<Byte, UInt32> = [0]",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto alias_and_constant_signature_type_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + alias_and_constant_signature_type_path.string()
    );
    assert(
        alias_and_constant_signature_type_output.find(
            "type alias 'Port' target type 'Outcome<UInt16>' supplies 1 type argument; type 'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(
        alias_and_constant_signature_type_output.find(
            "constant 'MAGIC' annotation type 'Array<Byte, UInt32>' requires an integer size as its second argument"
        ) != std::string::npos
    );
    assert(alias_and_constant_signature_type_output.find("define ") == std::string::npos);

    auto local_annotation_type_path = smoke_temp_root / "orison_cli_local_annotation_type.or";
    write_lines(
        local_annotation_type_path,
        std::vector<std::string> {
            "package demo.generics",
            "function copy<T>(value: T) -> T",
            "    let copied: Outcome<T> = value",
            "    copied",
            "function main() -> UInt32",
            "    var bytes: Array<Byte, UInt32> = [0]",
            "    0 as UInt32",
        }
    );
    auto local_annotation_type_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + local_annotation_type_path.string()
    );
    assert(
        local_annotation_type_output.find(
            "let binding 'copied' annotation type 'Outcome<T>' supplies 1 type argument; type 'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(
        local_annotation_type_output.find(
            "var binding 'bytes' annotation type 'Array<Byte, UInt32>' requires an integer size as its second argument"
        ) != std::string::npos
    );
    assert(local_annotation_type_output.find("define ") == std::string::npos);

    auto declaration_head_type_path = smoke_temp_root / "orison_cli_declaration_head_type.or";
    write_lines(
        declaration_head_type_path,
        std::vector<std::string> {
            "package demo.generics",
            "interface Contains<T>",
            "record Box<T>",
            "    value: T",
            "implements Contains<Outcome<T>> for Box<T>",
            "    function marker(this: shared This) -> Unit",
            "        return",
            "extend Array<Byte, UInt32>",
            "    function count(this: shared This) -> UInt32",
            "        0 as UInt32",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto declaration_head_type_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + declaration_head_type_path.string()
    );
    assert(
        declaration_head_type_output.find(
            "implementation 'Contains<Outcome<T>> for Box<T>' interface argument type 'Outcome<T>' supplies 1 type "
            "argument; type 'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(
        declaration_head_type_output.find(
            "extension receiver type 'Array<Byte, UInt32>' requires an integer size as its second argument"
        ) != std::string::npos
    );
    assert(declaration_head_type_output.find("define ") == std::string::npos);

    auto cast_target_type_path = smoke_temp_root / "orison_cli_cast_target_type.or";
    write_lines(
        cast_target_type_path,
        std::vector<std::string> {
            "package demo.generics",
            "function malformed_outcome() -> Unit",
            "    let value = 1 as Outcome<UInt32>",
            "    return",
            "function malformed_array() -> Unit",
            "    let value = 1 as Array<Byte, UInt32>",
            "    return",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto cast_target_type_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + cast_target_type_path.string()
    );
    assert(
        cast_target_type_output.find(
            "cast target type 'Outcome<UInt32>' supplies 1 type argument; type 'Outcome' requires 2"
        ) != std::string::npos
    );
    assert(
        cast_target_type_output.find(
            "cast target type 'Array<Byte, UInt32>' requires an integer size as its second argument"
        ) != std::string::npos
    );
    assert(cast_target_type_output.find("define ") == std::string::npos);

    auto unknown_local_type_path = smoke_temp_root / "orison_cli_unknown_local_type.or";
    write_lines(
        unknown_local_type_path,
        std::vector<std::string> {
            "package demo.generics",
            "function consume(value: Missing) -> Unit",
            "    return",
            "function malformed_cast() -> Unit",
            "    let value = 1 as Missing",
            "    return",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto unknown_local_type_output = read_failing_command_output(
        executable.string() + " --emit-llvm " + unknown_local_type_path.string()
    );
    assert(
        unknown_local_type_output.find(
            "function 'consume' parameter 'value' refers to unknown type 'Missing'"
        ) != std::string::npos
    );
    assert(
        unknown_local_type_output.find("cast target refers to unknown type 'Missing'") != std::string::npos
    );
    assert(unknown_local_type_output.find("define ") == std::string::npos);

    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_parameter.or",
        smoke_temp_root / "dynamic_array_generic_parameter"
    );
    assert_cli_emit_llvm_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_parameter.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_owned_parameter.or",
        smoke_temp_root / "dynamic_array_generic_owned_parameter"
    );
    assert_cli_emit_llvm_owned_dynamic_array_generic_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_owned_parameter.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_owned_element_projection.or",
        smoke_temp_root / "dynamic_array_generic_owned_element_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_owned_element_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_owned_element_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_owned_element_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_owned_element_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_owned_element_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_owned_element_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_call_result_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_call_result_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_call_result_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_call_result_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_call_result_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_local_call_result_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_local_call_result_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_call_result_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_ternary_call_result_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_ternary_call_result_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_ternary_call_result_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_ternary_call_result_projection.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection"
    );
    assert_cli_emit_llvm_dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_ternary_call_result_projection_mismatch.or",
        "let initializer has incompatible ternary arm source types: DynamicArray<Outer<UInt32>> and DynamicArray<Outer<UInt64>>"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_ternary_call_result_projection_mismatch.or",
        "second_inner_item argument 1 has incompatible ternary arm source types: DynamicArray<Outer<UInt32>> and DynamicArray<Outer<UInt64>>"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_local_call_result_projection_missing_drop.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_local_call_result_projection_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_call_result_projection_missing_drop.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_call_result_projection_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_fixed_array_projection_missing_drop.or",
        smoke_temp_root / "dynamic_array_generic_nested_fixed_array_projection_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_owned_element_projection_missing_drop.or",
        smoke_temp_root / "dynamic_array_generic_nested_owned_element_projection_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_owned_element_projection_missing_drop.or",
        smoke_temp_root / "dynamic_array_generic_owned_element_projection_missing_drop"
    );
    assert_cli_emit_llvm_owned_parameter_missing_drop_boundary(
        executable,
        fixtures / "dynamic_array_generic_owned_parameter_missing_drop.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_call_result_parameter.or",
        smoke_temp_root / "dynamic_array_generic_call_result_parameter"
    );
    assert_cli_emit_llvm_call_result_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_call_result_parameter.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_nested_call_result_parameter.or",
        smoke_temp_root / "dynamic_array_generic_nested_call_result_parameter"
    );
    assert_cli_emit_llvm_nested_call_result_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_nested_call_result_parameter.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_generic_local_call_result_parameter.or",
        smoke_temp_root / "dynamic_array_generic_local_call_result_parameter"
    );
    assert_cli_emit_llvm_local_call_result_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_local_call_result_parameter.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "generic_function_constructor_argument.or"
    );
    assert_cli_emit_llvm_generic_function_constructor_argument_fixture_success(
        executable,
        fixtures / "generic_function_constructor_argument.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "generic_function_ternary_constructor_argument.or"
    );
    assert_cli_emit_llvm_generic_function_ternary_constructor_argument_fixture_success(
        executable,
        fixtures / "generic_function_ternary_constructor_argument.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "generic_function_ternary_constructor_argument_mismatch.or",
        "call argument lowering failed: value argument 1 has incompatible ternary arm source types: Box<UInt32> and Box<UInt64>"
    );
    auto generic_method_path = smoke_temp_root / "orison_cli_generic_method_specialization.or";
    write_lines(generic_method_path, generic_method_lines());
    assert_cli_run_fixture_success(
        executable,
        generic_method_path
    );
    assert_cli_emit_llvm_generic_method_fixture_success(
        executable,
        generic_method_path
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "generic_method_inferred_receiver.or"
    );
    assert_cli_emit_llvm_generic_method_inferred_receiver_fixture_success(
        executable,
        fixtures / "generic_method_inferred_receiver.or"
    );
    auto generic_method_multiple_specializations_path =
        fixtures / "generic_method_multiple_specializations_run.or";
    assert_cli_run_fixture_success(executable, generic_method_multiple_specializations_path);
    auto generic_method_multiple_specializations_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_method_multiple_specializations_path.string()
    );
    assert(
        occurrence_count(
            generic_method_multiple_specializations_ir,
            "define i32 @method.Box_UInt32_.value_copy__UInt32(ptr %this)"
        ) == 1
    );
    assert(
        occurrence_count(
            generic_method_multiple_specializations_ir,
            "define i64 @method.Box_UInt64_.value_copy__UInt64(ptr %this)"
        ) == 1
    );
    assert(
        generic_method_multiple_specializations_ir.find(
            "call i32 @method.Box_UInt32_.value_copy__UInt32("
        ) != std::string::npos
    );
    assert(
        generic_method_multiple_specializations_ir.find(
            "call i64 @method.Box_UInt64_.value_copy__UInt64("
        ) != std::string::npos
    );
    assert_cli_emit_llvm_fixture_links_and_runs(
        executable,
        generic_method_multiple_specializations_path,
        smoke_temp_root / "generic_method_multiple_specializations_llvm"
    );
    assert_cli_emit_object_fixture_success(
        executable,
        generic_method_multiple_specializations_path,
        smoke_temp_root / "generic_method_multiple_specializations.o"
    );
    assert_cli_build_fixture_runs(
        executable,
        generic_method_multiple_specializations_path,
        smoke_temp_root / "generic_method_multiple_specializations_build"
    );
    auto generic_method_parameter_multiple_specializations_path =
        fixtures / "generic_method_parameter_multiple_specializations_run.or";
    assert_cli_run_fixture_success(executable, generic_method_parameter_multiple_specializations_path);
    auto generic_method_parameter_multiple_specializations_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        generic_method_parameter_multiple_specializations_path.string()
    );
    assert(
        occurrence_count(
            generic_method_parameter_multiple_specializations_ir,
            "define i32 @method.UInt32.select__UInt32(i32 %this, i32 %candidate)"
        ) == 1
    );
    assert(
        occurrence_count(
            generic_method_parameter_multiple_specializations_ir,
            "define i64 @method.UInt32.select__UInt64(i32 %this, i64 %candidate)"
        ) == 1
    );
    assert(
        generic_method_parameter_multiple_specializations_ir.find(
            "call i32 @method.UInt32.select__UInt32(i32 %seed, i32 13)"
        ) != std::string::npos
    );
    assert(
        generic_method_parameter_multiple_specializations_ir.find(
            "call i64 @method.UInt32.select__UInt64(i32 %seed, i64 29)"
        ) != std::string::npos
    );
    assert_cli_emit_llvm_fixture_links_and_runs(
        executable,
        generic_method_parameter_multiple_specializations_path,
        smoke_temp_root / "generic_method_parameter_multiple_specializations_llvm"
    );
    assert_cli_emit_object_fixture_success(
        executable,
        generic_method_parameter_multiple_specializations_path,
        smoke_temp_root / "generic_method_parameter_multiple_specializations.o"
    );
    assert_cli_build_fixture_runs(
        executable,
        generic_method_parameter_multiple_specializations_path,
        smoke_temp_root / "generic_method_parameter_multiple_specializations_build"
    );
    auto generic_receiver_method_multiple_specializations_path =
        fixtures / "generic_receiver_method_multiple_specializations_run.or";
    assert_cli_run_fixture_success(executable, generic_receiver_method_multiple_specializations_path);
    auto generic_receiver_method_multiple_specializations_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        generic_receiver_method_multiple_specializations_path.string()
    );
    assert(
        occurrence_count(
            generic_receiver_method_multiple_specializations_ir,
            "define i64 @method.Box_UInt32_.choose__UInt64__UInt32(ptr %this, i64 %candidate)"
        ) == 1
    );
    assert(
        occurrence_count(
            generic_receiver_method_multiple_specializations_ir,
            "define i32 @method.Box_UInt64_.choose__UInt32__UInt64(ptr %this, i32 %candidate)"
        ) == 1
    );
    assert(
        generic_receiver_method_multiple_specializations_ir.find(
            "call i64 @method.Box_UInt32_.choose__UInt64__UInt32("
        ) != std::string::npos
    );
    assert(
        generic_receiver_method_multiple_specializations_ir.find(
            "call i32 @method.Box_UInt64_.choose__UInt32__UInt64("
        ) != std::string::npos
    );
    assert_cli_emit_llvm_fixture_links_and_runs(
        executable,
        generic_receiver_method_multiple_specializations_path,
        smoke_temp_root / "generic_receiver_method_multiple_specializations_llvm"
    );
    assert_cli_emit_object_fixture_success(
        executable,
        generic_receiver_method_multiple_specializations_path,
        smoke_temp_root / "generic_receiver_method_multiple_specializations.o"
    );
    assert_cli_build_fixture_runs(
        executable,
        generic_receiver_method_multiple_specializations_path,
        smoke_temp_root / "generic_receiver_method_multiple_specializations_build"
    );
    auto generic_branch_local_method_alias_path =
        fixtures / "generic_branch_local_method_alias_run.or";
    assert_cli_run_fixture_success(executable, generic_branch_local_method_alias_path);
    auto generic_branch_local_method_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_branch_local_method_alias_path.string()
    );
    assert(generic_branch_local_method_alias_ir.find("%record.Box_UInt64_ = type { i64 }") != std::string::npos);
    assert(
        generic_branch_local_method_alias_ir.find(
            "%record.Envelope_UInt64_ = type { %record.Box_UInt64_ }"
        ) != std::string::npos
    );
    assert(
        generic_branch_local_method_alias_ir.find(
            "call i64 @method.UInt64.choose__UInt64(i64 %index, i64 %index)"
        ) != std::string::npos
    );
    assert(
        generic_branch_local_method_alias_ir.find(
            "call i64 @method.Box_UInt64_.value_copy__UInt64("
        ) != std::string::npos
    );
    assert(
        generic_branch_local_method_alias_ir.find("call i64 @identity__UInt64(i64 %copied)") !=
        std::string::npos
    );
    auto generic_switch_payload_alias_path =
        fixtures / "generic_switch_payload_alias_run.or";
    assert_cli_run_fixture_success(executable, generic_switch_payload_alias_path);
    auto generic_switch_payload_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_switch_payload_alias_path.string()
    );
    assert(generic_switch_payload_alias_ir.find("%record.Box_UInt64_ = type { i64 }") != std::string::npos);
    assert(
        generic_switch_payload_alias_ir.find(
            "%record.Envelope_UInt64_ = type { %record.Box_UInt64_ }"
        ) != std::string::npos
    );
    assert(
        generic_switch_payload_alias_ir.find("call i64 @method.UInt64.choose__UInt64(") !=
        std::string::npos
    );
    assert(
        generic_switch_payload_alias_ir.find("call i64 @method.Box_UInt64_.value_copy__UInt64(") !=
        std::string::npos
    );
    assert(generic_switch_payload_alias_ir.find("call i64 @identity__UInt64(") != std::string::npos);
    auto generic_loop_binding_alias_path =
        fixtures / "generic_loop_binding_alias_run.or";
    assert_cli_run_fixture_success(executable, generic_loop_binding_alias_path);
    auto generic_loop_binding_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_loop_binding_alias_path.string()
    );
    assert(generic_loop_binding_alias_ir.find("%record.Box_UInt64_ = type { i64 }") != std::string::npos);
    assert(
        generic_loop_binding_alias_ir.find(
            "%record.Envelope_UInt64_ = type { %record.Box_UInt64_ }"
        ) != std::string::npos
    );
    assert(
        generic_loop_binding_alias_ir.find("call i64 @method.UInt64.choose__UInt64(") !=
        std::string::npos
    );
    assert(
        generic_loop_binding_alias_ir.find("call i64 @method.Box_UInt64_.value_copy__UInt64(") !=
        std::string::npos
    );
    assert(generic_loop_binding_alias_ir.find("call i64 @identity__UInt64(") != std::string::npos);
    auto generic_dynamic_array_loop_alias_path =
        fixtures / "generic_dynamic_array_loop_alias_run.or";
    assert_cli_run_fixture_success(executable, generic_dynamic_array_loop_alias_path);
    auto generic_dynamic_array_loop_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_dynamic_array_loop_alias_path.string()
    );
    assert(
        generic_dynamic_array_loop_alias_ir.find("%record.Box_UInt64_ = type { i64 }") !=
        std::string::npos
    );
    assert(
        generic_dynamic_array_loop_alias_ir.find(
            "%record.Envelope_UInt64_ = type { %record.Box_UInt64_ }"
        ) != std::string::npos
    );
    assert(
        generic_dynamic_array_loop_alias_ir.find("call i64 @method.UInt64.choose__UInt64(") !=
        std::string::npos
    );
    assert(
        generic_dynamic_array_loop_alias_ir.find(
            "call i64 @method.Box_UInt64_.value_copy__UInt64("
        ) != std::string::npos
    );
    assert(
        generic_dynamic_array_loop_alias_ir.find("call i64 @identity__UInt64(") !=
        std::string::npos
    );
    auto generic_view_loop_alias_path = fixtures / "generic_view_loop_alias_build.or";
    assert_cli_run_fixture_success(executable, generic_view_loop_alias_path);
    auto generic_view_loop_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_view_loop_alias_path.string()
    );
    assert(generic_view_loop_alias_ir.find("%record.Box_UInt32_ = type { i32 }") != std::string::npos);
    assert(
        generic_view_loop_alias_ir.find(
            "%record.Envelope_UInt32_ = type { %record.Box_UInt32_ }"
        ) != std::string::npos
    );
    assert(
        generic_view_loop_alias_ir.find("call i32 @method.UInt32.choose__UInt32(") !=
        std::string::npos
    );
    assert(
        generic_view_loop_alias_ir.find("call i32 @method.Box_UInt32_.value_copy__UInt32(") !=
        std::string::npos
    );
    assert(generic_view_loop_alias_ir.find("call i32 @identity__UInt32(") != std::string::npos);
    auto generic_computed_dynamic_array_loop_alias_path =
        fixtures / "generic_computed_dynamic_array_loop_alias_run.or";
    assert_cli_run_fixture_success(executable, generic_computed_dynamic_array_loop_alias_path);
    auto generic_computed_dynamic_array_loop_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        generic_computed_dynamic_array_loop_alias_path.string()
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find(
            "define { ptr, i64, i64 } @forward_values({ ptr, i64, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find(
            "define { ptr, i64, i64 } @__orison_method.tests.fixtures.generic_computed_dynamic_array_loop_alias_run.UInt32.forward_values(i32 %this, "
            "{ ptr, i64, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find("%record.Envelope_UInt64_") !=
        std::string::npos
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find("%record.Envelope_UInt32_") !=
        std::string::npos
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find("call i64 @identity__UInt64(") !=
        std::string::npos
    );
    assert(
        generic_computed_dynamic_array_loop_alias_ir.find("call i32 @identity__UInt32(") !=
        std::string::npos
    );
    auto generic_computed_view_loop_alias_path =
        fixtures / "generic_computed_view_loop_alias_build.or";
    assert_cli_run_fixture_success(executable, generic_computed_view_loop_alias_path);
    auto generic_computed_view_loop_alias_ir = read_command_output(
        executable.string() + " --emit-llvm " + generic_computed_view_loop_alias_path.string()
    );
    assert(
        generic_computed_view_loop_alias_ir.find(
            "call { ptr, i64 } @forward_values({ ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        generic_computed_view_loop_alias_ir.find(
            "call { ptr, i64 } @__orison_method.tests.fixtures.generic_computed_view_loop_alias_build.UInt32.forward_values(i32 %seed, { ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        generic_computed_view_loop_alias_ir.find("%record.Envelope_UInt64_") !=
        std::string::npos
    );
    assert(
        generic_computed_view_loop_alias_ir.find("%record.Envelope_UInt32_") !=
        std::string::npos
    );
    assert(
        generic_computed_view_loop_alias_ir.find("call i64 @identity__UInt64(") !=
        std::string::npos
    );
    assert(
        generic_computed_view_loop_alias_ir.find("call i32 @identity__UInt32(") !=
        std::string::npos
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_method_parameter.or"
    );
    assert_cli_emit_llvm_dynamic_array_generic_method_fixture_success(
        executable,
        fixtures / "dynamic_array_generic_method_parameter.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "generic_method_ambiguous_specialization.or",
        "extension method 'Box<T>.value' is duplicated"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_length.or",
        smoke_temp_root / "dynamic_array_receiver_length"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_length.or"
    );
    auto dynamic_array_receiver_addressable_projection_path =
        fixtures / "dynamic_array_receiver_addressable_projection_count_run.or";
    assert_cli_run_fixture_success(
        executable,
        dynamic_array_receiver_addressable_projection_path
    );
    auto dynamic_array_receiver_addressable_projection_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        dynamic_array_receiver_addressable_projection_path.string()
    );
    assert(
        dynamic_array_receiver_addressable_projection_ir.find(
            "define i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %this)"
        ) != std::string::npos
    );
    assert(
        dynamic_array_receiver_addressable_projection_ir.find(
            "icmp ult i64 %index, 2"
        ) != std::string::npos
    );
    assert(
        dynamic_array_receiver_addressable_projection_ir.find(
            "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %tmp"
        ) != std::string::npos
    );
    assert(
        dynamic_array_receiver_addressable_projection_ir.find(
            "%dynamic_array_receiver_tmp"
        ) == std::string::npos
    );
    assert(
        dynamic_array_receiver_addressable_projection_ir.find(
            "call void @__orison_owned_cleanup.Shelf(ptr %shelf.addr)"
        ) != std::string::npos
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_addressable_projection_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_local_call_result_count.or",
        smoke_temp_root / "dynamic_array_receiver_local_call_result_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_local_call_result_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_local_call_result_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_call_result_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_call_result_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_call_result_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_call_result_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_ternary_call_result_count.or",
        smoke_temp_root / "dynamic_array_receiver_ternary_call_result_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_ternary_call_result_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_ternary_call_result_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_ternary_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_ternary_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_ternary_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_ternary_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_ternary_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_append_statement_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_append_statement.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_method_chain_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_method_chain_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_method_chain_append_statement_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_method_chain_append_statement.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_ternary_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_method_chain_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_method_chain_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_ternary_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_direct_owned_ternary_method_chain_append_statement_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_ternary_method_chain_append_statement.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_field_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_returned_aggregate_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_field_method_chain_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_field_method_chain_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_field_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_returned_aggregate_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_field_method_chain_append_statement_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_field_method_chain_append_statement.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_count.or",
        "dynamic_array_receiver_aggregate_tmp0.buckets.element1.values.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.buckets.element0.values.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_static_indexed_aggregate_field_method_chain_append_statement.or",
        "dynamic_array_receiver_aggregate_tmp0.buckets.element1.values.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.buckets.element0.values.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_count.or",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element1.values.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element0.values.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_nested_static_indexed_aggregate_field_method_chain_append_statement.or",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element1.values.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element0.values.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_count.or",
        "dynamic_array_receiver_aggregate_tmp0.right.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.left.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_aggregate_sibling_field_method_chain_append_statement.or",
        "dynamic_array_receiver_aggregate_tmp0.right.dynamic_array_cleanup",
        "dynamic_array_receiver_aggregate_tmp0.left.dynamic_array_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count.or",
        smoke_temp_root / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count.or",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element1.values.dynamic_array_cleanup"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_runtime_indexed_returned_aggregate_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement.or",
        smoke_temp_root / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_aggregate_sibling_method_chain_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement.or",
        "dynamic_array_receiver_aggregate_tmp0.grid.element1.element1.values.dynamic_array_cleanup"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_runtime_indexed_returned_aggregate_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_runtime_indexed_returned_aggregate_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_runtime_indexed_returned_aggregate_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_runtime_indexed_aggregate_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_count_missing_drop.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_count_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_touch_statement_missing_drop.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_touch_statement_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_direct_owned_method_chain_append_statement_missing_drop.or",
        smoke_temp_root / "dynamic_array_receiver_direct_owned_method_chain_append_statement_missing_drop"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_nested_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_nested_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_count_run.or",
        false
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_append_statement_run.or",
        true
    );
    assert_cli_emit_llvm_dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_returned_dynamic_array_element_sibling_descriptor_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_run.or",
        smoke_temp_root / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment"
    );
    assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_sibling_descriptor_assignment_success(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_static_indexed_aggregate_field_index_assignment_run.or",
        smoke_temp_root / "dynamic_array_returned_static_indexed_aggregate_field_index_assignment"
    );
    assert_cli_emit_llvm_dynamic_array_returned_static_indexed_assignment_keeps_selected_cleanup(
        executable,
        fixtures / "dynamic_array_returned_static_indexed_aggregate_field_index_assignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_assignment_outer_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_outer_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_outer_out_of_bounds.or"
    );
    assert_cli_emit_llvm_dynamic_array_returned_dynamic_array_element_assignment_inner_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_inner_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_returned_dynamic_array_element_sibling_descriptor_field_index_assignment_inner_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_dynamic_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_dynamic"
    );
    assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_success(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_dynamic_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_group_out_of_bounds.or",
        "group_index",
        "2"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_group_out_of_bounds.or"
    );
    assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_item_out_of_bounds.or",
        "item_index",
        "2"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_item_out_of_bounds.or"
    );
    assert_cli_emit_llvm_dynamic_array_returned_nested_runtime_indexed_assignment_out_of_bounds_success(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_value_out_of_bounds.or",
        "value_index",
        "1"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_returned_nested_runtime_indexed_aggregate_field_index_assignment_value_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_count_out_of_bounds.or"
    );
    auto addressable_dynamic_element_projection_path =
        fixtures / "dynamic_array_receiver_addressable_dynamic_element_projection_count_run.or";
    assert_cli_run_fixture_success(executable, addressable_dynamic_element_projection_path);
    auto addressable_dynamic_element_projection_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        addressable_dynamic_element_projection_path.string()
    );
    auto addressable_dynamic_element_count_call =
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %tmp";
    auto first_addressable_dynamic_element_count_call =
        addressable_dynamic_element_projection_ir.find(addressable_dynamic_element_count_call);
    assert(first_addressable_dynamic_element_count_call != std::string::npos);
    assert(
        addressable_dynamic_element_projection_ir.find(
            addressable_dynamic_element_count_call,
            first_addressable_dynamic_element_count_call + 1
        ) != std::string::npos
    );
    auto first_addressable_dynamic_element_bounds_check =
        addressable_dynamic_element_projection_ir.find(".in_bounds = icmp ult i64 %index");
    assert(first_addressable_dynamic_element_bounds_check != std::string::npos);
    assert(
        addressable_dynamic_element_projection_ir.find(
            ".in_bounds = icmp ult i64 %index",
            first_addressable_dynamic_element_bounds_check + 1
        ) != std::string::npos
    );
    assert(
        addressable_dynamic_element_projection_ir.find("%dynamic_array_receiver_tmp") ==
        std::string::npos
    );
    assert(
        addressable_dynamic_element_projection_ir.find(
            "%named_dynamic_array_receiver_descriptor"
        ) == std::string::npos
    );
    assert(
        addressable_dynamic_element_projection_ir.find(
            "call void @__orison_owned_cleanup.Holder(ptr %holder.addr)"
        ) != std::string::npos
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures /
            "dynamic_array_receiver_addressable_dynamic_element_projection_count_out_of_bounds.or"
    );
    auto nested_dynamic_element_projection_path =
        fixtures / "dynamic_array_receiver_nested_dynamic_element_projection_count_run.or";
    assert_cli_run_fixture_success(executable, nested_dynamic_element_projection_path);
    auto nested_dynamic_element_projection_ir = read_command_output(
        executable.string() + " --emit-llvm " + nested_dynamic_element_projection_path.string()
    );
    auto nested_dynamic_element_count_call =
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %tmp";
    auto first_nested_dynamic_element_count_call =
        nested_dynamic_element_projection_ir.find(nested_dynamic_element_count_call);
    assert(first_nested_dynamic_element_count_call != std::string::npos);
    assert(
        nested_dynamic_element_projection_ir.find(
            nested_dynamic_element_count_call,
            first_nested_dynamic_element_count_call + 1
        ) != std::string::npos
    );
    auto first_nested_group_bounds_check =
        nested_dynamic_element_projection_ir.find(".in_bounds = icmp ult i64 %group_index");
    assert(first_nested_group_bounds_check != std::string::npos);
    assert(
        nested_dynamic_element_projection_ir.find(
            ".in_bounds = icmp ult i64 %group_index",
            first_nested_group_bounds_check + 1
        ) != std::string::npos
    );
    auto first_nested_leaf_bounds_check =
        nested_dynamic_element_projection_ir.find(".in_bounds = icmp ult i64 %leaf_index");
    assert(first_nested_leaf_bounds_check != std::string::npos);
    assert(
        nested_dynamic_element_projection_ir.find(
            ".in_bounds = icmp ult i64 %leaf_index",
            first_nested_leaf_bounds_check + 1
        ) != std::string::npos
    );
    assert(
        nested_dynamic_element_projection_ir.find("%dynamic_array_receiver_tmp") ==
        std::string::npos
    );
    assert(
        nested_dynamic_element_projection_ir.find(
            "%named_dynamic_array_receiver_descriptor"
        ) == std::string::npos
    );
    assert(
        nested_dynamic_element_projection_ir.find(
            "call void @__orison_owned_cleanup.Holder(ptr %holder.addr)"
        ) != std::string::npos
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures /
            "dynamic_array_receiver_nested_dynamic_element_projection_outer_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures /
            "dynamic_array_receiver_nested_dynamic_element_projection_inner_out_of_bounds.or"
    );
    auto choice_payload_borrow_path =
        fixtures / "dynamic_array_receiver_choice_payload_borrow_count_run.or";
    assert_cli_run_fixture_success(executable, choice_payload_borrow_path);
    auto choice_payload_borrow_ir = read_command_output(
        executable.string() + " --emit-llvm " + choice_payload_borrow_path.string()
    );
    auto choice_payload_borrow_count_call =
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %tmp";
    auto first_choice_payload_borrow_count_call =
        choice_payload_borrow_ir.find(choice_payload_borrow_count_call);
    assert(first_choice_payload_borrow_count_call != std::string::npos);
    assert(
        choice_payload_borrow_ir.find(
            choice_payload_borrow_count_call,
            first_choice_payload_borrow_count_call + 1
        ) != std::string::npos
    );
    auto first_choice_payload_borrow_bounds_check =
        choice_payload_borrow_ir.find(".in_bounds = icmp ult i64 %index");
    assert(first_choice_payload_borrow_bounds_check != std::string::npos);
    assert(
        choice_payload_borrow_ir.find(
            ".in_bounds = icmp ult i64 %index",
            first_choice_payload_borrow_bounds_check + 1
        ) != std::string::npos
    );
    assert(
        choice_payload_borrow_ir.find("%dynamic_array_receiver_tmp") == std::string::npos
    );
    assert(
        choice_payload_borrow_ir.find("%named_dynamic_array_receiver_descriptor") ==
        std::string::npos
    );
    assert(choice_payload_borrow_ir.find("items.dynamic_array_cleanup") != std::string::npos);
    assert(
        choice_payload_borrow_ir.find("call void @__orison_owned_cleanup.Packet") ==
        std::string::npos
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_borrow_count_out_of_bounds.or"
    );
    auto multi_variant_payload_borrow_path =
        fixtures / "dynamic_array_receiver_multi_variant_payload_borrow_count_run.or";
    assert_cli_run_fixture_success(executable, multi_variant_payload_borrow_path);
    auto multi_variant_payload_borrow_ir = read_command_output(
        executable.string() + " --emit-llvm " + multi_variant_payload_borrow_path.string()
    );
    assert(
        multi_variant_payload_borrow_ir.find("load { { ptr, i64, i64 }, i32 }") !=
        std::string::npos
    );
    assert(
        multi_variant_payload_borrow_ir.find("load { i32, { ptr, i64, i64 } }") !=
        std::string::npos
    );
    auto multi_variant_payload_borrow_count_call =
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %tmp";
    assert(occurrence_count(
        multi_variant_payload_borrow_ir,
        multi_variant_payload_borrow_count_call
    ) == 4);
    auto multi_variant_payload_borrow_bounds_check =
        ".in_bounds = icmp ult i64 %index";
    assert(occurrence_count(
        multi_variant_payload_borrow_ir,
        multi_variant_payload_borrow_bounds_check
    ) == 4);
    auto multi_variant_payload_borrow_cleanup =
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup";
    assert(occurrence_count(
        multi_variant_payload_borrow_ir,
        multi_variant_payload_borrow_cleanup
    ) == 2);
    assert(
        multi_variant_payload_borrow_ir.find(
            "call void @__orison_owned_cleanup.Packet"
        ) == std::string::npos
    );
    assert(
        multi_variant_payload_borrow_ir.find("%dynamic_array_receiver_tmp") ==
        std::string::npos
    );
    assert(
        multi_variant_payload_borrow_ir.find("%named_dynamic_array_receiver_descriptor") ==
        std::string::npos
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_payload_borrow_count_out_of_bounds.or"
    );
    auto direct_payload_borrow_path =
        fixtures / "dynamic_array_receiver_multi_variant_direct_payload_borrow_count_run.or";
    assert_cli_run_fixture_success(executable, direct_payload_borrow_path);
    auto direct_payload_borrow_ir = read_command_output(
        executable.string() + " --emit-llvm " + direct_payload_borrow_path.string()
    );
    assert(
        direct_payload_borrow_ir.find("load { { ptr, i64, i64 }, i32 }") !=
        std::string::npos
    );
    assert(
        direct_payload_borrow_ir.find("load { i32, { ptr, i64, i64 } }") !=
        std::string::npos
    );
    assert(occurrence_count(
        direct_payload_borrow_ir,
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %items.addr)"
    ) == 2);
    assert(occurrence_count(
        direct_payload_borrow_ir,
        "call i64 @method.DynamicArray_UInt32_.count__UInt32(ptr %items.addr.1)"
    ) == 2);
    assert(occurrence_count(
        direct_payload_borrow_ir,
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup"
    ) == 2);
    assert(direct_payload_borrow_ir.find(".in_bounds = icmp ult") == std::string::npos);
    assert(
        direct_payload_borrow_ir.find("%addressable_receiver.dynamic_array") ==
        std::string::npos
    );
    assert(
        direct_payload_borrow_ir.find("%dynamic_array_receiver_tmp") == std::string::npos
    );
    assert(
        direct_payload_borrow_ir.find("%named_dynamic_array_receiver_descriptor") ==
        std::string::npos
    );
    assert(
        direct_payload_borrow_ir.find("call void @__orison_owned_cleanup.Packet") ==
        std::string::npos
    );
    auto direct_owned_payload_borrow_path =
        fixtures / "dynamic_array_receiver_multi_variant_direct_owned_payload_borrow_count_run.or";
    assert_cli_run_fixture_success(executable, direct_owned_payload_borrow_path);
    auto direct_owned_payload_borrow_ir = read_command_output(
        executable.string() + " --emit-llvm " + direct_owned_payload_borrow_path.string()
    );
    assert(occurrence_count(
        direct_owned_payload_borrow_ir,
        "call i64 @method.DynamicArray_Bucket_.count__Bucket(ptr %items.addr)"
    ) == 2);
    assert(occurrence_count(
        direct_owned_payload_borrow_ir,
        "call i64 @method.DynamicArray_Bucket_.count__Bucket(ptr %items.addr.1)"
    ) == 2);
    auto direct_owned_payload_element_cleanup =
        "call void @__orison_owned_cleanup.Bucket(ptr %items.dynamic_array_cleanup";
    auto direct_owned_payload_outer_cleanup =
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup";
    assert(occurrence_count(
        direct_owned_payload_borrow_ir,
        direct_owned_payload_element_cleanup
    ) == 2);
    assert(occurrence_count(
        direct_owned_payload_borrow_ir,
        direct_owned_payload_outer_cleanup
    ) == 2);
    auto first_direct_owned_payload_element_cleanup =
        direct_owned_payload_borrow_ir.find(direct_owned_payload_element_cleanup);
    auto first_direct_owned_payload_outer_cleanup = direct_owned_payload_borrow_ir.find(
        direct_owned_payload_outer_cleanup,
        first_direct_owned_payload_element_cleanup
    );
    auto second_direct_owned_payload_element_cleanup = direct_owned_payload_borrow_ir.find(
        direct_owned_payload_element_cleanup,
        first_direct_owned_payload_outer_cleanup
    );
    auto second_direct_owned_payload_outer_cleanup = direct_owned_payload_borrow_ir.find(
        direct_owned_payload_outer_cleanup,
        second_direct_owned_payload_element_cleanup
    );
    assert(first_direct_owned_payload_element_cleanup < first_direct_owned_payload_outer_cleanup);
    assert(first_direct_owned_payload_outer_cleanup < second_direct_owned_payload_element_cleanup);
    assert(second_direct_owned_payload_element_cleanup < second_direct_owned_payload_outer_cleanup);
    assert(
        direct_owned_payload_borrow_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr %Bucket.drop.values.cleanup.data"
        ) != std::string::npos
    );
    assert(
        direct_owned_payload_borrow_ir.find(".in_bounds = icmp ult") == std::string::npos
    );
    assert(
        direct_owned_payload_borrow_ir.find("%addressable_receiver.dynamic_array") ==
        std::string::npos
    );
    assert(
        direct_owned_payload_borrow_ir.find("%dynamic_array_receiver_tmp") ==
        std::string::npos
    );
    assert(
        direct_owned_payload_borrow_ir.find("call void @__orison_owned_cleanup.Packet") ==
        std::string::npos
    );
    auto direct_choice_element_payload_borrow_path =
        fixtures /
        "dynamic_array_receiver_multi_variant_direct_choice_element_payload_borrow_count_run.or";
    assert_cli_run_fixture_success(executable, direct_choice_element_payload_borrow_path);
    auto direct_choice_element_payload_borrow_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        direct_choice_element_payload_borrow_path.string()
    );
    assert(occurrence_count(
        direct_choice_element_payload_borrow_ir,
        "call i64 @method.DynamicArray_Item_.count__Item(ptr %items.addr)"
    ) == 2);
    assert(occurrence_count(
        direct_choice_element_payload_borrow_ir,
        "call i64 @method.DynamicArray_Item_.count__Item(ptr %items.addr.1)"
    ) == 2);
    assert(
        direct_choice_element_payload_borrow_ir.find(
            "%Item.drop.Values.is_active = icmp eq i32 %Item.drop.tag, 0"
        ) != std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find(
            "%Item.drop.Group.is_active = icmp eq i32 %Item.drop.tag, 1"
        ) != std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Item.drop.Values.values.cleanup.data"
        ) != std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Item.drop.Group.values.cleanup.data"
        ) != std::string::npos
    );
    auto direct_choice_element_cleanup =
        "call void @__orison_owned_cleanup.Item(ptr %items.dynamic_array_cleanup";
    auto direct_choice_element_outer_cleanup =
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup";
    assert(occurrence_count(
        direct_choice_element_payload_borrow_ir,
        direct_choice_element_cleanup
    ) == 2);
    assert(occurrence_count(
        direct_choice_element_payload_borrow_ir,
        direct_choice_element_outer_cleanup
    ) == 2);
    assert(
        direct_choice_element_payload_borrow_ir.find(".in_bounds = icmp ult") ==
        std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find("%addressable_receiver.dynamic_array") ==
        std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find("%dynamic_array_receiver_tmp") ==
        std::string::npos
    );
    assert(
        direct_choice_element_payload_borrow_ir.find(
            "call void @__orison_owned_cleanup.Packet"
        ) == std::string::npos
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_reuse_rejected.or",
        "use after move: holder.items[index].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_reuse_rejected",
        "use after move: holder.items[index].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_reuse_rejected.or",
        "use after move: holder.items[(index + zero)].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_reuse_rejected",
        "use after move: holder.items[(index + zero)].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement_reuse_rejected.or",
        "use after move: holder.items[index].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_field_method_chain_append_statement_reuse_rejected",
        "use after move: holder.items[index].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_reuse_rejected.or",
        "use after move: holder.items[(index + zero)].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_reuse_rejected",
        "use after move: holder.items[(index + zero)].values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_computed_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_reuse_rejected.or",
        "use after move: holder.items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_reuse_rejected",
        "use after move: holder.items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        "use after move: holder.items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_reuse_rejected",
        "use after move: holder.items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_named_dynamic_array_element_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_reuse_rejected.or",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_reuse_rejected",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_choice_payload_nested_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_reuse_rejected",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_choice_payload_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_multi_payload_choice_nested_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_reuse_rejected.or",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_reuse_rejected",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_run.or",
        smoke_temp_root / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_multi_variant_choice_nested_count_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_reuse_rejected.or",
        "use after move: items[(index + zero)].box.values",
        "switch case ownership mismatch"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_reuse_rejected",
        "use after move: items[(index + zero)].box.values",
        "switch case ownership mismatch"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_variant_choice_computed_index_nested_field_method_chain_count_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_run.or",
        smoke_temp_root / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_multi_payload_choice_nested_append_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_run.or"
    );
    assert_cli_emit_llvm_receiver_method_chain_reuse_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_receiver_method_chain_reuse_production_failures(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_reuse_rejected",
        "use after move: items[(index + zero)].box.values",
        "lowering does not yet support this return expression"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_named_dynamic_array_element_nested_append_out_of_bounds_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_multi_payload_choice_computed_index_nested_field_method_chain_append_statement_out_of_bounds.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_ternary_call_result_count_mismatch.or",
        "let initializer has incompatible ternary arm source types: DynamicArray<UInt32> and DynamicArray<UInt64>"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_ternary_owned_methods.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_ternary_owned_methods_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_ternary_owned_methods.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_ternary_owned_methods_missing_drop.or",
        smoke_temp_root / "dynamic_array_receiver_ternary_owned_methods_missing_drop"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_append_scalar.or"
    );
    assert_cli_emit_llvm_dynamic_array_receiver_append_scalar_fixture_success(
        executable,
        fixtures / "dynamic_array_receiver_append_scalar.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_complete_contract.or"
    );
    assert_cli_emit_llvm_dynamic_array_complete_contract_fixture_success(
        executable,
        fixtures / "dynamic_array_complete_contract.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_dynamic_array_return_payload_run.or"
    );
    assert_cli_emit_llvm_choice_dynamic_array_return_payload_fixture_success(
        executable,
        fixtures / "choice_dynamic_array_return_payload_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_element_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_element_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_element_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_record_element_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_record_element_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_record_element_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_record_sibling_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_record_sibling_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_record_sibling_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_index_nested_record_sibling_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_computed_index_nested_record_sibling_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_index_nested_record_sibling_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_dynamic_index_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_dynamic_index_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_dynamic_index_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_sibling_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_sibling_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_sibling_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_multi_field_record_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_nested_dynamic_index_multi_field_record_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_dynamic_index_multi_field_record_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_returned_nested_record_field_move_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_returned_nested_record_field_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_returned_nested_record_field_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_returned_fixed_array_record_field_move_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_returned_fixed_array_record_field_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_returned_fixed_array_record_field_move_run.or"
    );
    }

    if (run_mode("dynamic_array_cleanup_owned_result")) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_three_case_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_three_case_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_three_case_nested_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_three_case_nested_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_three_case_mixed_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_three_case_mixed_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_named_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_named_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_named_chained_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_named_chained_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_named_helper_call_local_return_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_named_helper_call_local_return_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_scratch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_scratch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_alias_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_alias_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_nested_alias_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_nested_alias_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_asymmetric_alias_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_asymmetric_alias_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_alias_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_alias_helper_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_alias_helper_call_local_return_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_alias_helper_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_three_local_helper_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_three_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_distinct_local_names_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_distinct_locals_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_mixed_direct_distinct_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_mixed_direct_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_nested_argument_local_chain_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_nested_local_chain_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_chained_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_chained_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_nested_helper_argument_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_nested_helper_argument_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_owned_result_ternary_local_return_branch_consumer_asymmetric_nested_helper_argument_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_asymmetric_nested_helper_argument_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_asymmetric_stored_helper_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_asymmetric_stored_helper_cleanup"
    );
    }

    if (run_mode("dynamic_array_cleanup_returned")) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_aggregate_field_stored_choice_payload_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_aggregate_field_stored_choice_payload_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_aggregate_field_stored_choice_payload_branch_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_aggregate_field_stored_choice_payload_branch_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_stored_choice_payload_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_stored_choice_payload_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_stored_choice_payload_branch_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_stored_choice_payload_branch_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_distinct_stored_choice_payload_branch_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_distinct_stored_choice_payload_branch_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_distinct_stored_choice_payload_switch_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_distinct_stored_choice_payload_switch_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_multi_hop_forwarding_run.or",
        smoke_temp_root / "dynamic_array_returned_multi_hop_forwarding"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_alias_chain_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_alias_chain_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_helper_call_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_helper_call_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_choice_payload_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_choice_payload_owned_computed_for_cleanup"
    );
    }

    if (run_mode("dynamic_array_cleanup_control")) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_choice_payload_switch_binding_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_choice_payload_switch_binding_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_choice_payload_final_switch_binding_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_choice_payload_final_switch_binding_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_local_final_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_local_final_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_local_final_if_consumed_owner_cleanup_run.or",
        smoke_temp_root / "dynamic_array_local_final_if_consumed_owner_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_local_final_switch_case_cleanup_run.or",
        smoke_temp_root / "dynamic_array_local_final_switch_case_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_local_final_switch_consumed_owner_cleanup_run.or",
        smoke_temp_root / "dynamic_array_local_final_switch_consumed_owner_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_parameter_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_parameter_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_parameter_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_parameter_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_final_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_final_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_final_switch_case_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_final_switch_case_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_returned_local_final_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_returned_local_final_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_returned_local_final_switch_case_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_returned_local_final_switch_case_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_nested_final_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_nested_final_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_nested_final_switch_case_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_nested_final_switch_case_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_direct_nested_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_direct_nested_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_direct_nested_switch_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_direct_nested_switch_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_if_switch_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_if_switch_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_switch_if_branch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_switch_if_branch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_multi_nested_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_multi_nested_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_multi_nested_switch_consumed_scratch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_multi_nested_switch_consumed_scratch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_multi_nested_switch_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_multi_nested_switch_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_if_two_switches_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_if_two_switches_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_if_two_switches_consumed_scratch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_if_two_switches_consumed_scratch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_if_two_switches_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_if_two_switches_helper_call_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_switch_two_ifs_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_switch_two_ifs_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_switch_two_ifs_helper_call_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_switch_two_ifs_helper_call_cleanup"
    );
    }

    if (run_any_mode({"dynamic_array_cleanup_forwarded", "dynamic_array_cleanup_returned_final"})) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_nested_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    }

    if (run_any_mode({"dynamic_array_cleanup_forwarded", "dynamic_array_cleanup_forwarded_computed"})) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_ternary_argument_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_ternary_argument_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_if_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_if_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_switch_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_switch_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_if_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_if_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_switch_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_switch_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_if_switch_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_if_switch_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_switch_if_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_switch_if_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_if_switch_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_if_switch_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_final_switch_if_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_final_switch_if_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_let_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_let_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_local_alias_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_local_alias_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_local_alias_harmless_local_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_local_alias_harmless_local_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_local_alias_multi_harmless_locals_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_local_alias_multi_harmless_locals_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_multi_hop_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_multi_hop_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_parameter_depth8_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_parameter_depth8_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_returned_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_returned_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_forwarded_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_forwarded_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_forwarded_returned_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_forwarded_returned_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_forwarded_returned_nested_aggregate_field_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_static_indexed_aggregate_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_static_indexed_aggregate_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_nested_static_indexed_aggregate_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_nested_static_indexed_aggregate_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_aggregate_field_helper_extra_statement_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_aggregate_field_helper_extra_statement_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_static_indexed_aggregate_helper_extra_statement_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_static_indexed_aggregate_helper_extra_statement_owned_computed_for_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_helper_extra_statement_owned_computed_for_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_helper_extra_statement_owned_computed_for_cleanup"
    );
    }

    if (run_any_mode({"dynamic_array_cleanup_forwarded", "dynamic_array_cleanup_forwarded_final"})) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_forwarded_returned_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_forwarded_returned_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_switch_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_switch_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_switch_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_switch_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_mixed_forwarded_returned_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_switch_mixed_forwarded_returned_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_switch_mixed_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_switch_mixed_forwarded_returned_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_switch_mixed_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_switch_mixed_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_switch_mixed_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_switch_mixed_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_final_if_branch_local_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_final_switch_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_final_switch_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_sibling_final_if_cleanup_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_sibling_final_if_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_cleanup"
    );
    assert_cli_emit_llvm_returned_nested_sibling_after_primary_cleanup_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_cleanup_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_switch_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_switch"
    );
    assert_cli_emit_llvm_returned_nested_sibling_after_primary_cleanup_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_switch_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_if_run.or",
        smoke_temp_root / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_if"
    );
    assert_cli_emit_llvm_returned_nested_sibling_after_primary_cleanup_success(
        executable,
        fixtures / "dynamic_array_branch_mixed_forwarded_returned_nested_aggregate_field_sibling_after_primary_final_if_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_cleanup_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_final_switch_run.or",
        smoke_temp_root / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_final_switch"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_returned_nested_aggregate_field_sibling_after_primary_final_if_run.or",
        smoke_temp_root / "dynamic_array_branch_returned_nested_aggregate_field_sibling_after_primary_final_if"
    );
    assert_cli_emit_llvm_existing_fixture_short_failure(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_reuse_rejected.or",
        "use after move: returned.inner.sibling"
    );
    assert_cli_emit_llvm_existing_fixture_short_failure(
        executable,
        fixtures / "dynamic_array_returned_nested_aggregate_field_sibling_after_primary_final_switch_reuse_rejected.or",
        "use after move: returned.inner.sibling"
    );
    assert_cli_emit_llvm_existing_fixture_short_failure(
        executable,
        fixtures / "dynamic_array_branch_returned_nested_aggregate_field_sibling_after_primary_final_if_reuse_rejected.or",
        "use after move: returned.inner.sibling"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup_run.or",
        smoke_temp_root / "dynamic_array_forwarded_returned_nested_aggregate_field_final_switch_branch_local_cleanup"
    );
    }

    if (run_any_mode({"dynamic_array_cleanup_forwarded", "dynamic_array_cleanup_wrapper"})) {
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_result_ternary_local_return_branch_consumer_result_nested_ternary_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_result_nested_ternary_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_owned_result_ternary_local_return_branch_consumer_result_nested_ternary_asymmetric_wrapper_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_owned_result_ternary_branch_consumer_result_nested_ternary_asymmetric_wrapper_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_owned_result_ternary_local_return_branch_consumer_result_nested_ternary_mixed_wrapper_cleanup_run.or",
        smoke_temp_root / "dynamic_array_owned_result_ternary_branch_consumer_result_nested_ternary_mixed_wrapper_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_owned_result_ternary_local_return_branch_consumer_result_nested_ternary_nested_wrapper_argument_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_owned_result_ternary_branch_consumer_result_nested_ternary_nested_wrapper_argument_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures /
            "dynamic_array_owned_result_ternary_local_return_branch_consumer_result_nested_ternary_wrapper_result_final_consumer_cleanup_run.or",
        smoke_temp_root /
            "dynamic_array_owned_result_ternary_branch_consumer_result_nested_ternary_wrapper_result_final_consumer_cleanup"
    );
    }

    if (run_mode("core")) {
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_fixed_array_record_field_move_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_constructor_fixed_array_record_field_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_fixed_array_record_field_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_member_path_move_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_constructor_member_path_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_nested_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_nested_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_nested_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_nested_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_second_nested_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_nested_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_variant_nested_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_variant_nested_member_path_reuse_rejected.or",
        "use after move: holder.items"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_indexed_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_variant_indexed_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_indexed_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_variant_indexed_member_path_sibling_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_variant_indexed_member_path_reuse_rejected.or",
        "use after move: holder.items.element0"
    );
    }

    if (run_mode("runtime_indexed_cleanup")) {
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_owned_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_cleanup_audit_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_owned_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_dynamic_array_cleanup_audit_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_dynamic_array_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_cleanup"
    );
    assert_cli_runtime_indexed_multi_candidate_cleanup_audit_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_two_function_candidates.or"
    );
    assert_cli_runtime_indexed_same_function_cleanup_audit_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_two_candidates.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_two_candidates.or",
        smoke_temp_root / "runtime_indexed_cleanup_same_function_two_candidates"
    );
    assert_cli_runtime_indexed_same_function_cleanup_audit_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_candidates.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_candidates.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_candidates.or",
        smoke_temp_root / "runtime_indexed_cleanup_non_overlapping"
    );
    assert_cli_runtime_indexed_nested_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_nested_run.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_cleanup_nested_run.or",
        smoke_temp_root / "runtime_indexed_cleanup_nested_run"
    );
    assert_cli_runtime_indexed_choice_payload_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_choice_payload_run.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_cleanup_choice_payload_run.or",
        smoke_temp_root / "runtime_indexed_cleanup_choice_payload_run"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_sibling_transfer.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_member_transfers.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_nested_member_sibling_transfers.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_branch_computed_member_transfer.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_switch_computed_member_transfer.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_transfer.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_sibling_transfer.or"
    );
    assert_cli_runtime_indexed_member_cleanup_audit_distinguishes_promoted_readiness(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_sibling_transfer.or"
    );
    assert_cli_runtime_indexed_two_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_member_transfers.or"
    );
    assert_cli_runtime_indexed_branch_computed_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_branch_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_switch_computed_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_switch_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_choice_payload_computed_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_choice_payload_nested_computed_member_cleanup_readiness_fixture_ready(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_sibling_transfer.or"
    );
    assert_cli_runtime_indexed_single_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_transfer.or"
    );
    assert_cli_runtime_indexed_two_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_member_transfers.or"
    );
    assert_cli_runtime_indexed_two_nested_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_nested_member_sibling_transfers.or"
    );
    assert_cli_runtime_indexed_branch_computed_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_branch_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_switch_computed_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_switch_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_choice_payload_computed_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_transfer.or"
    );
    assert_cli_runtime_indexed_choice_payload_nested_computed_member_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_transfer.or"
    );
    assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_reuse_rejected.or",
        "use after move: items[(index + zero)]"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_choice_payload_member_reuse_rejected",
        "use after move: items[(index + zero)]"
    );
    assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_reuse_rejected.or",
        "use after move: holder.items[(index + zero)]"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_choice_payload_nested_member_reuse_rejected",
        "use after move: holder.items[(index + zero)]"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_cleanup_run.or",
        smoke_temp_root / "runtime_indexed_choice_payload_computed_member_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_cleanup_run.or",
        smoke_temp_root / "runtime_indexed_choice_payload_nested_computed_member_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_sibling_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_nested_member"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_member_transfers.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_two_owner"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_two_computed_nested_member_sibling_transfers.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_two_nested_owner"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_branch_computed_member_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_branch_computed"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_switch_computed_member_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_switch_computed"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_computed_member_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_choice_payload"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_choice_payload_nested_computed_member_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_choice_payload_nested"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_transfer.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_single_member"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_sibling_member_transfer_run.or",
        smoke_temp_root / "runtime_indexed_member_cleanup_sibling_member"
    );
    assert_cli_runtime_indexed_scalar_same_function_cleanup_audit_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_scalar_candidates.or"
    );
    assert_cli_runtime_indexed_scalar_cleanup_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_scalar_candidates.or"
    );
    assert_cli_runtime_indexed_cleanup_emit_llvm_fixture_links_and_runs(
        executable,
        fixtures / "runtime_indexed_cleanup_same_function_non_overlapping_scalar_candidates.or",
        smoke_temp_root / "runtime_indexed_cleanup_non_overlapping_scalar"
    );
    assert_cli_runtime_indexed_constructor_move_readiness_fixture_ready(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_owned_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_constructor_move_plan_metadata(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or",
        "{ ptr, i64, i64 }",
        "none",
        "ready",
        "false"
    );
    assert_cli_runtime_indexed_constructor_move_ir_shape(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or",
        "24",
        "ready",
        "blocked",
        "present",
        "present",
        "absent",
        "absent",
        "present",
        "present"
    );
    assert_cli_runtime_indexed_constructor_move_plan_metadata(
        executable,
        fixtures / "runtime_indexed_fixed_array_constructor_computed_index_move_run.or",
        "[2 x %record.Inner]",
        "2",
        "blocked",
        "true"
    );
    assert_cli_runtime_indexed_constructor_move_ir_shape(
        executable,
        fixtures / "runtime_indexed_fixed_array_constructor_computed_index_move_run.or",
        "19",
        "blocked",
        "ready",
        "absent",
        "absent",
        "present",
        "present",
        "absent",
        "absent"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "runtime_indexed_fixed_array_typed_local_reuse_rejected.or",
        "use after move: items[index]"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_member_path_sibling_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_variant_computed_index_member_path_reuse_rejected.or",
        "use after move: holder.items[index]"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_move_run.or",
        smoke_temp_root / "runtime_indexed_record_constructor_computed_index_member_path_move"
    );
    assert_cli_runtime_indexed_constructor_fixed_array_guard_fixture_success(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_move_run.or",
        "0"
    );
    assert_cli_runtime_indexed_constructor_fixed_array_guard_fixture_success(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_move_out_of_bounds.or",
        "2"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_move_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_sibling_run.or",
        smoke_temp_root / "runtime_indexed_record_constructor_computed_index_member_path_sibling"
    );
    assert_cli_emit_llvm_runtime_indexed_fixed_constructor_reuse_failure(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_reuse_rejected.or",
        "use after move: holder.items[index]"
    );
    assert_cli_runtime_indexed_fixed_constructor_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_record_constructor_computed_index_member_path_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_record_constructor_reuse_rejected",
        "use after move: holder.items[index]"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_move_run.or",
        smoke_temp_root / "runtime_indexed_choice_constructor_computed_index_member_path_move"
    );
    assert_cli_runtime_indexed_constructor_fixed_array_guard_fixture_success(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_move_out_of_bounds.or",
        "2"
    );
    assert_cli_run_existing_fixture_failure(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_move_out_of_bounds.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_sibling_run.or",
        smoke_temp_root / "runtime_indexed_choice_constructor_computed_index_member_path_sibling"
    );
    assert_cli_emit_llvm_runtime_indexed_fixed_constructor_reuse_failure(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_reuse_rejected.or",
        "use after move: holder.items[index]"
    );
    assert_cli_runtime_indexed_fixed_constructor_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_choice_constructor_computed_index_member_path_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_choice_constructor_reuse_rejected",
        "use after move: holder.items[index]"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_indexed_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_indexed_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_indexed_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_indexed_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_second_indexed_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_indexed_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_indexed_member_path_sibling_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_multi_payload_second_indexed_member_path_sibling_move_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_payload_indexed_member_path_reuse_rejected.or",
        "use after move: holder.items.element0"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_computed_index_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_multi_payload_second_computed_index_member_path_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_payload_nested_member_path_reuse_rejected.or",
        "use after move: holder.items"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_multi_payload_second_nested_member_path_reuse_rejected.or",
        "use after move: holder.items"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_owned_constructor_member_path_reuse_rejected.or",
        "use after move: holder.items"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_member_path_reuse_rejected.or",
        "use after move: holder.values"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_nested_member_path_move_run.or",
        smoke_temp_root / "dynamic_array_owned_constructor_nested_member_path_move"
    );
    assert_cli_emit_llvm_dynamic_array_owned_constructor_nested_member_path_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_nested_member_path_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_owned_constructor_nested_member_path_reuse_rejected.or",
        "use after move: nested.holder.items"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_indexed_member_path_move_run.or",
        smoke_temp_root / "dynamic_array_owned_constructor_indexed_member_path_move"
    );
    assert_cli_emit_llvm_dynamic_array_owned_constructor_indexed_member_path_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_indexed_member_path_move_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_indexed_member_path_sibling_move_run.or",
        smoke_temp_root / "dynamic_array_owned_constructor_indexed_member_path_sibling_move"
    );
    assert_cli_emit_llvm_dynamic_array_owned_constructor_indexed_member_path_sibling_move_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_owned_constructor_indexed_member_path_reuse_rejected.or",
        "use after move: holder.items.element0"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_constructor_computed_index_member_path_move_run.or",
        smoke_temp_root / "dynamic_array_owned_constructor_computed_index_member_path_move"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move"
    );
    assert_cli_runtime_indexed_dynamic_array_default_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_move_run.or"
    );
    assert_cli_runtime_indexed_dynamic_array_default_sibling_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_sibling_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_sibling_run.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_direct_sibling"
    );
    assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_sibling_then_reuse_rejected.or",
        "use after move: items[index]"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_sibling_then_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_direct_sibling_reuse_rejected",
        "use after move: items[index]"
    );
    assert_cli_runtime_indexed_dynamic_array_default_computed_sibling_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_member_path_sibling_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_member_path_sibling_run.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_computed_sibling"
    );
    assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_member_path_sibling_then_reuse_rejected.or",
        "use after move: items[(index + zero)]"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_member_path_sibling_then_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_computed_sibling_reuse_rejected",
        "use after move: items[(index + zero)]"
    );
    assert_cli_runtime_indexed_dynamic_array_default_computed_sibling_emit_llvm_fixture_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_sibling_path_run.or"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_sibling_path_run.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_nested_sibling_path"
    );
    assert_cli_emit_llvm_runtime_indexed_dynamic_array_member_reuse_failure(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_sibling_path_then_reuse_rejected.or",
        "use after move: items[(index + zero)]"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_sibling_path_then_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_nested_sibling_reuse_rejected",
        "use after move: items[(index + zero)]"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_expression_nested_member_compiler_derived_sibling_cleanup.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_nested_member_compiler_derived_sibling_cleanup"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_branch_returned_owned_computed_distinct_owner_run.or",
        smoke_temp_root / "dynamic_array_branch_returned_owned_computed_distinct_owner_run"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_switch_returned_owned_computed_distinct_owner_run.or",
        smoke_temp_root / "dynamic_array_switch_returned_owned_computed_distinct_owner_run"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_distinct_owner_ternary_scalar_for_run.or",
        smoke_temp_root / "dynamic_array_distinct_owner_ternary_scalar_for_run"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_distinct_owner_ternary_owned_for_run.or",
        smoke_temp_root / "dynamic_array_distinct_owner_ternary_owned_for_run"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_projected_distinct_owner_ternary_owned_for_run.or",
        smoke_temp_root / "dynamic_array_projected_distinct_owner_ternary_owned_for_run"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_nested_projected_distinct_owner_ternary_owned_for_run.or",
        smoke_temp_root / "dynamic_array_nested_projected_distinct_owner_ternary_owned_for_run"
    );
    assert_cli_production_failures_containing_without(
        executable,
        fixtures / "dynamic_array_nested_projected_distinct_owner_ternary_left_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_nested_projected_distinct_owner_ternary_left_reuse_rejected",
        "use after move: left.inner.values",
        "lowering does not yet support"
    );
    assert_cli_production_failures_containing_without(
        executable,
        fixtures / "dynamic_array_nested_projected_distinct_owner_ternary_right_reuse_rejected.or",
        smoke_temp_root / "dynamic_array_nested_projected_distinct_owner_ternary_right_reuse_rejected",
        "use after move: right.inner.values",
        "lowering does not yet support"
    );
    assert_cli_computed_dynamic_array_owner_mismatch_production_failures(
        executable,
        fixtures / "dynamic_array_computed_nested_owner_mismatch_iterable_rejected.or",
        smoke_temp_root / "dynamic_array_computed_nested_owner_mismatch_iterable_rejected",
        "computed DynamicArray ownership plan ternary branch owner mismatch source DynamicArray<UInt32> "
        "element UInt32 owners items items other [ownership join blocked] [cleanup owner blocked] (metadata only)"
    );
    assert_cli_computed_dynamic_array_owner_mismatch_production_failures(
        executable,
        fixtures / "dynamic_array_computed_local_nested_owner_mismatch_iterable_rejected.or",
        smoke_temp_root / "dynamic_array_computed_local_nested_owner_mismatch_iterable_rejected",
        "computed DynamicArray ownership plan ternary branch owner mismatch source DynamicArray<UInt32> "
        "element UInt32 owners items items other [ownership join blocked] [cleanup owner blocked] (metadata only)"
    );
    assert_cli_runtime_indexed_dynamic_array_member_reuse_production_failures(
        executable,
        fixtures / "runtime_indexed_dynamic_array_constructor_computed_index_member_path_reuse_rejected.or",
        smoke_temp_root / "runtime_indexed_dynamic_array_direct_member_reuse_rejected",
        "use after move: items[index]"
    );
    }

    if (run_mode("core")) {
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_indexed_member_path_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_indexed_member_path_move_fixture_success(
        executable,
        fixtures / "choice_constructor_indexed_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_choice_constructor_indexed_member_path_sibling_move_fixture_success(
        executable,
        fixtures / "choice_constructor_indexed_member_path_sibling_move_run.or"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "choice_constructor_indexed_member_path_reuse_rejected.or",
        "use after move: holder.items.element0"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "choice_constructor_computed_index_member_path_move_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multi_field_indexed_record_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_multi_field_indexed_record_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multi_field_indexed_record_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multi_field_nested_record_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_multi_field_nested_record_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multi_field_nested_record_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_multi_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_nested_multi_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_nested_multi_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_multidimensional_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_computed_multidimensional_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_literal_computed_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_mixed_multidimensional_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_literal_computed_multidimensional_record_field_reassignment_run.or",
        "holder.grid.element0.element.values"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_literal_multidimensional_record_field_reassignment_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_mixed_multidimensional_record_field_reassignment_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_computed_literal_multidimensional_record_field_reassignment_run.or",
        "holder.grid.element.element0.values"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_field_scope_cleanup_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_field_scope_cleanup_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_field_scope_cleanup_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_field_scope_cleanup_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_nested_field_scope_cleanup_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_nested_field_scope_cleanup_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_field_scope_cleanup_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_indexed_field_scope_cleanup_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_indexed_field_scope_cleanup_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_scope_cleanup_run.or"
    );
    assert_cli_emit_llvm_dynamic_array_owned_direct_indexed_scope_cleanup_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_direct_indexed_scope_cleanup_run.or"
    );
    }

    if (run_mode("dynamic_array_safety_boundaries")) {
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_receiver_owned_read_rejected.or",
        "DynamicArray index read of owned element requires a non-owning projection"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_local_owned_read_rejected.or",
        "DynamicArray index read of owned element requires a non-owning projection"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "dynamic_array_owned_projection_rejected.or",
        "DynamicArray element path read of owned projection requires a non-owning scalar projection"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_owned_element_scalar_projection_run.or",
        smoke_temp_root / "dynamic_array_owned_element_scalar_projection"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_var_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_return_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_assignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_runtime_projection_assignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_reinitialization_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_sibling_assignment_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_projection_parent_reinitialization_run.or"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_static_indexed_parent_reinitialization_run.or"
    );
    auto aggregate_static_indexed_parent_reinitialization_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_static_indexed_parent_reinitialization_run.or").string()
    );
    auto aggregate_static_indexed_parent_live_cleanup =
        aggregate_static_indexed_parent_reinitialization_ir.find(
            "%box.items.element1.values.dynamic_array_reassign_cleanup"
        );
    auto aggregate_static_indexed_parent_store = aggregate_static_indexed_parent_reinitialization_ir.find(
        "store %record.Box",
        aggregate_static_indexed_parent_live_cleanup
    );
    assert(aggregate_static_indexed_parent_live_cleanup != std::string::npos);
    assert(aggregate_static_indexed_parent_store != std::string::npos);
    assert(aggregate_static_indexed_parent_live_cleanup < aggregate_static_indexed_parent_store);
    assert(aggregate_static_indexed_parent_reinitialization_ir.find(
        "%box.items.element0.values.dynamic_array_reassign_cleanup"
    ) == std::string::npos);
    auto aggregate_projection_parent_reinitialization_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_projection_parent_reinitialization_run.or").string()
    );
    auto aggregate_projection_parent_live_cleanup = aggregate_projection_parent_reinitialization_ir.find(
        "%box.sibling.values.dynamic_array_reassign_cleanup"
    );
    auto aggregate_projection_parent_store = aggregate_projection_parent_reinitialization_ir.find(
        "store %record.Box",
        aggregate_projection_parent_live_cleanup
    );
    assert(aggregate_projection_parent_live_cleanup != std::string::npos);
    assert(aggregate_projection_parent_store != std::string::npos);
    assert(aggregate_projection_parent_live_cleanup < aggregate_projection_parent_store);
    assert(aggregate_projection_parent_reinitialization_ir.find(
        "%box.child.values.dynamic_array_reassign_cleanup"
    ) == std::string::npos);
    auto aggregate_projection_reinitialization_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_projection_reinitialization_run.or").string()
    );
    auto aggregate_projection_reinitialization_value =
        aggregate_projection_reinitialization_ir.find("@make_values(i32 23)");
    auto aggregate_projection_reinitialization_store = aggregate_projection_reinitialization_ir.find(
        "store %record.Nested",
        aggregate_projection_reinitialization_value
    );
    auto aggregate_projection_reseeded_cleanup = aggregate_projection_reinitialization_ir.find(
        "%box.child.values.addr",
        aggregate_projection_reinitialization_store
    );
    assert(aggregate_projection_reinitialization_value != std::string::npos);
    assert(aggregate_projection_reinitialization_store != std::string::npos);
    assert(aggregate_projection_reseeded_cleanup != std::string::npos);
    assert(aggregate_projection_reinitialization_ir.find("%box.child.dynamic_array_reassign_cleanup") ==
        std::string::npos);
    auto aggregate_projection_assignment_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_projection_assignment_run.or").string()
    );
    auto aggregate_projection_assignment_cleanup = aggregate_projection_assignment_ir.find(
        "%selected.values.dynamic_array_reassign_cleanup"
    );
    auto aggregate_projection_assignment_store = aggregate_projection_assignment_ir.find(
        "store %record.Nested",
        aggregate_projection_assignment_cleanup
    );
    assert(aggregate_projection_assignment_cleanup != std::string::npos);
    assert(aggregate_projection_assignment_store != std::string::npos);
    assert(aggregate_projection_assignment_cleanup < aggregate_projection_assignment_store);
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "aggregate_owned_projection_binding_reuse_rejected.or",
        "use after move: box.child"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "aggregate_owned_projection_assignment_reuse_rejected.or",
        "use after move: box.child"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_runtime_projection_parent_reinitialization_run.or"
    );
    auto aggregate_runtime_parent_reinitialization_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_runtime_projection_parent_reinitialization_run.or").string()
    );
    auto aggregate_runtime_parent_index_mutation = aggregate_runtime_parent_reinitialization_ir.find(
        "store i64 1, ptr %index.addr"
    );
    auto aggregate_runtime_parent_cleanup_anchor = aggregate_runtime_parent_reinitialization_ir.find(
        "br label %box.items.runtime_cleanup.entry",
        aggregate_runtime_parent_index_mutation
    );
    auto aggregate_runtime_parent_store = aggregate_runtime_parent_reinitialization_ir.find(
        "store %record.Box",
        aggregate_runtime_parent_cleanup_anchor
    );
    auto aggregate_runtime_parent_skip_compare = aggregate_runtime_parent_reinitialization_ir.find(
        "%box.items.runtime_cleanup.skip_moved = icmp eq i64",
        aggregate_runtime_parent_store
    );
    auto aggregate_runtime_parent_cleanup = aggregate_runtime_parent_reinitialization_ir.find(
        "call void @__orison_owned_cleanup.Item",
        aggregate_runtime_parent_skip_compare
    );
    auto aggregate_runtime_parent_cleanup_exit = aggregate_runtime_parent_reinitialization_ir.find(
        "br label %box.runtime_reassign_continue.",
        aggregate_runtime_parent_cleanup
    );
    assert(aggregate_runtime_parent_index_mutation != std::string::npos);
    assert(aggregate_runtime_parent_cleanup_anchor != std::string::npos);
    assert(aggregate_runtime_parent_store != std::string::npos);
    assert(aggregate_runtime_parent_skip_compare != std::string::npos);
    assert(aggregate_runtime_parent_cleanup != std::string::npos);
    assert(aggregate_runtime_parent_cleanup_exit != std::string::npos);
    assert(aggregate_runtime_parent_reinitialization_ir.find(
        "load i64, ptr %index.addr",
        aggregate_runtime_parent_index_mutation
    ) == std::string::npos);
    assert(aggregate_runtime_parent_index_mutation < aggregate_runtime_parent_cleanup_anchor);
    assert(aggregate_runtime_parent_cleanup_anchor < aggregate_runtime_parent_store);
    assert(aggregate_runtime_parent_store < aggregate_runtime_parent_skip_compare);
    assert(aggregate_runtime_parent_skip_compare < aggregate_runtime_parent_cleanup);
    assert(aggregate_runtime_parent_cleanup < aggregate_runtime_parent_cleanup_exit);
    assert(aggregate_runtime_parent_reinitialization_ir.find(
        "%box.items.element0.values.dynamic_array_reassign_cleanup"
    ) == std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "aggregate_owned_runtime_member_parent_reinitialization_run.or"
    );
    auto aggregate_runtime_member_parent_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "aggregate_owned_runtime_member_parent_reinitialization_run.or").string()
    );
    auto aggregate_runtime_member_helper_start = aggregate_runtime_member_parent_ir.find(
        "define void @__orison_member_cleanup.Item.except.selected"
    );
    auto aggregate_runtime_member_helper_end = aggregate_runtime_member_parent_ir.find(
        "}\n",
        aggregate_runtime_member_helper_start
    );
    auto aggregate_runtime_member_index_mutation = aggregate_runtime_member_parent_ir.find(
        "store i64 1, ptr %index.addr"
    );
    auto aggregate_runtime_member_cleanup_entry = aggregate_runtime_member_parent_ir.find(
        "br label %box.items.member_cleanup.entry",
        aggregate_runtime_member_index_mutation
    );
    auto aggregate_runtime_member_parent_store = aggregate_runtime_member_parent_ir.find(
        "store %record.Box",
        aggregate_runtime_member_cleanup_entry
    );
    auto aggregate_runtime_member_helper_call = aggregate_runtime_member_parent_ir.find(
        "call void @__orison_member_cleanup.Item.except.selected",
        aggregate_runtime_member_parent_store
    );
    auto aggregate_runtime_member_cleanup_exit = aggregate_runtime_member_parent_ir.find(
        "br label %box.items.final-cleanup",
        aggregate_runtime_member_helper_call
    );
    assert(aggregate_runtime_member_helper_start != std::string::npos);
    assert(aggregate_runtime_member_helper_end != std::string::npos);
    auto aggregate_runtime_member_helper = aggregate_runtime_member_parent_ir.substr(
        aggregate_runtime_member_helper_start,
        aggregate_runtime_member_helper_end - aggregate_runtime_member_helper_start
    );
    assert(aggregate_runtime_member_helper.find("@__orison_owned_cleanup.Sibling") != std::string::npos);
    assert(aggregate_runtime_member_helper.find("@__orison_owned_cleanup.Payload") == std::string::npos);
    assert(aggregate_runtime_member_index_mutation != std::string::npos);
    assert(aggregate_runtime_member_cleanup_entry != std::string::npos);
    assert(aggregate_runtime_member_parent_store != std::string::npos);
    assert(aggregate_runtime_member_helper_call != std::string::npos);
    assert(aggregate_runtime_member_cleanup_exit != std::string::npos);
    assert(aggregate_runtime_member_parent_ir.find(
        "load i64, ptr %index.addr",
        aggregate_runtime_member_index_mutation
    ) == std::string::npos);
    assert(aggregate_runtime_member_parent_ir.find(
        "%box.items.runtime_member_reassign_skip"
    ) != std::string::npos);
    assert(aggregate_runtime_member_parent_ir.find(
        "%box.items.element1.selected.values.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert(aggregate_runtime_member_index_mutation < aggregate_runtime_member_cleanup_entry);
    assert(aggregate_runtime_member_cleanup_entry < aggregate_runtime_member_parent_store);
    assert(aggregate_runtime_member_parent_store < aggregate_runtime_member_helper_call);
    assert(aggregate_runtime_member_helper_call < aggregate_runtime_member_cleanup_exit);
    assert_cli_run_fixture_success(
        executable,
        fixtures /
            "aggregate_owned_runtime_member_dynamic_array_sibling_parent_reinitialization_run.or"
    );
    auto aggregate_runtime_member_dynamic_array_sibling_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures /
            "aggregate_owned_runtime_member_dynamic_array_sibling_parent_reinitialization_run.or").string()
    );
    auto aggregate_runtime_member_dynamic_array_helper_start =
        aggregate_runtime_member_dynamic_array_sibling_ir.find(
            "define void @__orison_member_cleanup.Item.except.selected"
        );
    auto aggregate_runtime_member_dynamic_array_helper_end =
        aggregate_runtime_member_dynamic_array_sibling_ir.find(
            "}\n",
            aggregate_runtime_member_dynamic_array_helper_start
        );
    assert(aggregate_runtime_member_dynamic_array_helper_start != std::string::npos);
    assert(aggregate_runtime_member_dynamic_array_helper_end != std::string::npos);
    auto aggregate_runtime_member_dynamic_array_helper =
        aggregate_runtime_member_dynamic_array_sibling_ir.substr(
            aggregate_runtime_member_dynamic_array_helper_start,
            aggregate_runtime_member_dynamic_array_helper_end -
                aggregate_runtime_member_dynamic_array_helper_start
        );
    assert(aggregate_runtime_member_dynamic_array_helper.find(
        "%Item.member_cleanup.sibling.descriptor = load { ptr, i64, i64 }"
    ) != std::string::npos);
    assert(aggregate_runtime_member_dynamic_array_helper.find(
        "call void @__orison_dynamic_array_deallocate"
    ) != std::string::npos);
    assert(aggregate_runtime_member_dynamic_array_helper.find(
        "store { ptr, i64, i64 } zeroinitializer, ptr %Item.member_cleanup.sibling.addr"
    ) != std::string::npos);
    assert(aggregate_runtime_member_dynamic_array_sibling_ir.find(
        "%box.items.runtime_member_reassign_skip"
    ) != std::string::npos);
    assert(aggregate_runtime_member_dynamic_array_sibling_ir.find(
        "%box.items.element1.selected.values.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures /
            "aggregate_owned_runtime_member_owned_dynamic_array_sibling_parent_reinitialization_run.or"
    );
    auto aggregate_runtime_member_owned_dynamic_array_sibling_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures /
            "aggregate_owned_runtime_member_owned_dynamic_array_sibling_parent_reinitialization_run.or").string()
    );
    auto aggregate_runtime_member_owned_dynamic_array_helper_start =
        aggregate_runtime_member_owned_dynamic_array_sibling_ir.find(
            "define void @__orison_member_cleanup.Item.except.selected"
        );
    auto aggregate_runtime_member_owned_dynamic_array_helper_end =
        aggregate_runtime_member_owned_dynamic_array_sibling_ir.find(
            "}\n",
            aggregate_runtime_member_owned_dynamic_array_helper_start
        );
    assert(aggregate_runtime_member_owned_dynamic_array_helper_start != std::string::npos);
    assert(aggregate_runtime_member_owned_dynamic_array_helper_end != std::string::npos);
    auto aggregate_runtime_member_owned_dynamic_array_helper =
        aggregate_runtime_member_owned_dynamic_array_sibling_ir.substr(
            aggregate_runtime_member_owned_dynamic_array_helper_start,
            aggregate_runtime_member_owned_dynamic_array_helper_end -
                aggregate_runtime_member_owned_dynamic_array_helper_start
        );
    auto aggregate_runtime_member_owned_dynamic_array_element_cleanup =
        aggregate_runtime_member_owned_dynamic_array_helper.find(
            "call void @__orison_owned_cleanup.Sibling"
        );
    auto aggregate_runtime_member_owned_dynamic_array_deallocate =
        aggregate_runtime_member_owned_dynamic_array_helper.find(
            "call void @__orison_dynamic_array_deallocate",
            aggregate_runtime_member_owned_dynamic_array_element_cleanup
        );
    assert(aggregate_runtime_member_owned_dynamic_array_helper.find(
        "%Item.member_cleanup.siblings.drop.walk"
    ) != std::string::npos);
    assert(aggregate_runtime_member_owned_dynamic_array_element_cleanup != std::string::npos);
    assert(aggregate_runtime_member_owned_dynamic_array_deallocate != std::string::npos);
    assert(aggregate_runtime_member_owned_dynamic_array_element_cleanup <
        aggregate_runtime_member_owned_dynamic_array_deallocate);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_runtime_member_parent_reinitialization_run.or"
    );
    auto dynamic_array_runtime_member_parent_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "dynamic_array_owned_runtime_member_parent_reinitialization_run.or").string()
    );
    auto dynamic_array_runtime_member_index_mutation =
        dynamic_array_runtime_member_parent_ir.find("store i64 1, ptr %index.addr");
    auto dynamic_array_runtime_member_cleanup_entry =
        dynamic_array_runtime_member_parent_ir.find(
            "br label %items.member_cleanup.entry",
            dynamic_array_runtime_member_index_mutation
        );
    auto dynamic_array_runtime_member_final_cleanup =
        dynamic_array_runtime_member_parent_ir.find(
            "items.final-cleanup:",
            dynamic_array_runtime_member_cleanup_entry
        );
    auto dynamic_array_runtime_member_replacement_store =
        dynamic_array_runtime_member_parent_ir.find(
            "store { ptr, i64, i64 } %tmp6, ptr %items.addr",
            dynamic_array_runtime_member_final_cleanup
        );
    auto dynamic_array_runtime_member_helper_call =
        dynamic_array_runtime_member_parent_ir.find(
            "call void @__orison_member_cleanup.Item.except.selected",
            dynamic_array_runtime_member_replacement_store
        );
    auto dynamic_array_runtime_member_element_cleanup =
        dynamic_array_runtime_member_parent_ir.find(
            "call void @__orison_owned_cleanup.Item",
            dynamic_array_runtime_member_helper_call
        );
    auto dynamic_array_runtime_member_deallocate =
        dynamic_array_runtime_member_parent_ir.find(
            "call void @__orison_dynamic_array_deallocate",
            dynamic_array_runtime_member_element_cleanup
        );
    auto dynamic_array_runtime_member_zero =
        dynamic_array_runtime_member_parent_ir.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr",
            dynamic_array_runtime_member_deallocate
        );
    auto dynamic_array_runtime_member_cleanup_exit =
        dynamic_array_runtime_member_parent_ir.find(
            "br label %items.final-cleanup",
            dynamic_array_runtime_member_zero
        );
    assert(dynamic_array_runtime_member_index_mutation != std::string::npos);
    assert(dynamic_array_runtime_member_cleanup_entry != std::string::npos);
    assert(dynamic_array_runtime_member_final_cleanup != std::string::npos);
    assert(dynamic_array_runtime_member_replacement_store != std::string::npos);
    assert(dynamic_array_runtime_member_helper_call != std::string::npos);
    assert(dynamic_array_runtime_member_element_cleanup != std::string::npos);
    assert(dynamic_array_runtime_member_deallocate != std::string::npos);
    assert(dynamic_array_runtime_member_zero != std::string::npos);
    assert(dynamic_array_runtime_member_cleanup_exit != std::string::npos);
    assert(dynamic_array_runtime_member_parent_ir.find(
        "load i64, ptr %index.addr",
        dynamic_array_runtime_member_index_mutation
    ) == std::string::npos);
    assert(dynamic_array_runtime_member_parent_ir.find(
        "%items.member_cleanup.is_moved = icmp eq i64 %items.member_cleanup.index, %tmp1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_owned_runtime_member_ancestor_reinitialization_run.or"
    );
    auto dynamic_array_runtime_member_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "dynamic_array_owned_runtime_member_ancestor_reinitialization_run.or").string()
    );
    auto dynamic_array_runtime_member_ancestor_mutation =
        dynamic_array_runtime_member_ancestor_ir.find("store i64 1, ptr %index.addr");
    auto dynamic_array_runtime_member_ancestor_entry =
        dynamic_array_runtime_member_ancestor_ir.find(
            "br label %box.items.member_cleanup.entry",
            dynamic_array_runtime_member_ancestor_mutation
        );
    auto dynamic_array_runtime_member_ancestor_final_cleanup =
        dynamic_array_runtime_member_ancestor_ir.find(
            "box.items.final-cleanup:",
            dynamic_array_runtime_member_ancestor_entry
        );
    auto dynamic_array_runtime_member_marker_cleanup =
        dynamic_array_runtime_member_ancestor_ir.find(
            "%box.marker.dynamic_array_reassign_cleanup",
            dynamic_array_runtime_member_ancestor_final_cleanup
        );
    auto dynamic_array_runtime_member_marker_deallocate =
        dynamic_array_runtime_member_ancestor_ir.find(
            "call void @__orison_dynamic_array_deallocate",
            dynamic_array_runtime_member_marker_cleanup
        );
    auto dynamic_array_runtime_member_ancestor_store =
        dynamic_array_runtime_member_ancestor_ir.find(
            "store %record.Box %tmp9, ptr %box.addr",
            dynamic_array_runtime_member_marker_deallocate
        );
    auto dynamic_array_runtime_member_ancestor_exit =
        dynamic_array_runtime_member_ancestor_ir.find(
            "br label %box.items.final-cleanup",
            dynamic_array_runtime_member_ancestor_store
        );
    assert(dynamic_array_runtime_member_ancestor_mutation != std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_entry != std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_final_cleanup != std::string::npos);
    assert(dynamic_array_runtime_member_marker_cleanup != std::string::npos);
    assert(dynamic_array_runtime_member_marker_deallocate != std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_store != std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_exit != std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_ir.find(
        "load i64, ptr %index.addr",
        dynamic_array_runtime_member_ancestor_mutation
    ) == std::string::npos);
    assert(dynamic_array_runtime_member_ancestor_ir.find(
        "%box.items.member_cleanup.is_moved = icmp eq i64 "
        "%box.items.member_cleanup.index, %tmp4"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_three_runtime_members_parent_reinitialization_run.or"
    );
    auto dynamic_array_three_runtime_members_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "dynamic_array_three_runtime_members_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        dynamic_array_three_runtime_members_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %items.member_cleanup.moved.addr"
    ) == 2);
    assert(occurrence_count(
        dynamic_array_three_runtime_members_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %items.member_cleanup.moved.addr"
    ) == 1);
    assert(dynamic_array_three_runtime_members_ir.find(
        "%items.member_cleanup.is_moved.1 = icmp eq i64"
    ) != std::string::npos);
    assert(dynamic_array_three_runtime_members_ir.find(
        "%items.member_cleanup.is_moved.2 = icmp eq i64"
    ) != std::string::npos);
    assert(dynamic_array_three_runtime_members_ir.find(
        "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "dynamic_array_three_runtime_members_ancestor_reinitialization_run.or"
    );
    auto dynamic_array_three_runtime_members_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "dynamic_array_three_runtime_members_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        dynamic_array_three_runtime_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %box.items.member_cleanup.moved.addr"
    ) == 2);
    assert(occurrence_count(
        dynamic_array_three_runtime_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %box.items.member_cleanup.moved.addr"
    ) == 1);
    assert(dynamic_array_three_runtime_members_ancestor_ir.find(
        "%box.items.member_cleanup.is_moved.2 = icmp eq i64"
    ) != std::string::npos);
    assert(dynamic_array_three_runtime_members_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures /
            "dynamic_array_runtime_members_repeated_index_parent_reinitialization_rejected.or",
        "use after move: items[first_index]"
    );
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_elements_parent_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_elements_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_two_runtime_elements_parent_reinitialization_run.or").string()
    );
    auto fixed_array_two_runtime_elements_branch = fixed_array_two_runtime_elements_ir.find(
        "br label %items.runtime_cleanup.entry"
    );
    auto fixed_array_two_runtime_elements_continuation = fixed_array_two_runtime_elements_ir.find(
        "items.runtime_reassign_continue.",
        fixed_array_two_runtime_elements_branch
    );
    auto fixed_array_two_runtime_elements_store = fixed_array_two_runtime_elements_ir.find(
        "store [3 x %record.Item] %tmp",
        fixed_array_two_runtime_elements_continuation
    );
    auto fixed_array_two_runtime_elements_first_check = fixed_array_two_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved = icmp eq i64"
    );
    auto fixed_array_two_runtime_elements_second_check = fixed_array_two_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.1 = icmp eq i64",
        fixed_array_two_runtime_elements_first_check
    );
    auto fixed_array_two_runtime_elements_combined_check = fixed_array_two_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.combined.1 = or i1",
        fixed_array_two_runtime_elements_second_check
    );
    auto fixed_array_two_runtime_elements_cleanup = fixed_array_two_runtime_elements_ir.find(
        "call void @__orison_owned_cleanup.Item",
        fixed_array_two_runtime_elements_combined_check
    );
    auto fixed_array_two_runtime_elements_exit = fixed_array_two_runtime_elements_ir.find(
        "br label %items.runtime_reassign_continue.",
        fixed_array_two_runtime_elements_cleanup
    );
    assert(fixed_array_two_runtime_elements_branch != std::string::npos);
    assert(fixed_array_two_runtime_elements_continuation != std::string::npos);
    assert(fixed_array_two_runtime_elements_store != std::string::npos);
    assert(fixed_array_two_runtime_elements_first_check != std::string::npos);
    assert(fixed_array_two_runtime_elements_second_check != std::string::npos);
    assert(fixed_array_two_runtime_elements_combined_check != std::string::npos);
    assert(fixed_array_two_runtime_elements_cleanup != std::string::npos);
    assert(fixed_array_two_runtime_elements_exit != std::string::npos);
    assert(fixed_array_two_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.2"
    ) == std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_elements_ancestor_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_elements_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_two_runtime_elements_ancestor_reinitialization_run.or").string()
    );
    auto fixed_array_two_runtime_elements_ancestor_branch =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "br label %box.items.runtime_cleanup.entry"
        );
    auto fixed_array_two_runtime_elements_ancestor_marker_cleanup =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "%box.marker.dynamic_array_reassign_cleanup",
            fixed_array_two_runtime_elements_ancestor_branch
        );
    auto fixed_array_two_runtime_elements_ancestor_store =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "store %record.Box %tmp",
            fixed_array_two_runtime_elements_ancestor_marker_cleanup
        );
    auto fixed_array_two_runtime_elements_ancestor_combined_check =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "%box.items.runtime_cleanup.skip_moved.combined.1 = or i1",
            fixed_array_two_runtime_elements_ancestor_store
        );
    auto fixed_array_two_runtime_elements_ancestor_cleanup =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "call void @__orison_owned_cleanup.Item",
            fixed_array_two_runtime_elements_ancestor_combined_check
        );
    auto fixed_array_two_runtime_elements_ancestor_exit =
        fixed_array_two_runtime_elements_ancestor_ir.find(
            "br label %box.runtime_reassign_continue.",
            fixed_array_two_runtime_elements_ancestor_cleanup
        );
    assert(fixed_array_two_runtime_elements_ancestor_branch != std::string::npos);
    assert(fixed_array_two_runtime_elements_ancestor_marker_cleanup != std::string::npos);
    assert(fixed_array_two_runtime_elements_ancestor_store != std::string::npos);
    assert(fixed_array_two_runtime_elements_ancestor_combined_check != std::string::npos);
    assert(fixed_array_two_runtime_elements_ancestor_cleanup != std::string::npos);
    assert(fixed_array_two_runtime_elements_ancestor_exit != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_same_member_parent_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_same_member_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_two_runtime_same_member_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_two_runtime_same_member_ir,
        "define void @__orison_member_cleanup.Item.except.selected(ptr %value)"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_same_member_ir,
        "call void @__orison_member_cleanup.Item.except.selected(ptr %"
    ) == 2);
    assert(fixed_array_two_runtime_same_member_ir.find(
        ".combined.1 = or i1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_same_member_ancestor_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_same_member_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_two_runtime_same_member_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_two_runtime_same_member_ancestor_ir,
        "define void @__orison_member_cleanup.Item.except.selected(ptr %value)"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_same_member_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.selected(ptr %"
    ) == 2);
    assert(fixed_array_two_runtime_same_member_ancestor_ir.find(
        "%box.items.runtime_member_reassign_skip"
    ) != std::string::npos);
    assert(fixed_array_two_runtime_same_member_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_same_member_parent_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_same_member_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_same_member_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_same_member_ir,
        "define void @__orison_member_cleanup.Item.except.selected(ptr %value)"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_same_member_ir,
        "call void @__orison_member_cleanup.Item.except.selected(ptr %"
    ) == 3);
    assert(occurrence_count(
        fixed_array_three_runtime_same_member_ir,
        ".combined.2 = or i1"
    ) == 4);
    assert(fixed_array_three_runtime_same_member_ir.find(
        ".combined.3 = or i1"
    ) == std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_same_member_ancestor_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_same_member_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_same_member_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_same_member_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.selected(ptr %"
    ) == 3);
    assert(occurrence_count(
        fixed_array_three_runtime_same_member_ancestor_ir,
        ".combined.2 = or i1"
    ) == 4);
    assert(fixed_array_three_runtime_same_member_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_different_members_parent_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_different_members_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_different_members_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ir,
        "call void @__orison_member_cleanup.Item.except.middle(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ir,
        ".combined.2 = or i1"
    ) == 3);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_different_members_ancestor_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_different_members_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_different_members_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.middle(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(fixed_array_three_runtime_different_members_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert(occurrence_count(
        fixed_array_three_runtime_different_members_ancestor_ir,
        ".combined.2 = or i1"
    ) == 3);
    assert(fixed_array_three_runtime_different_members_ancestor_ir.find(
        ".combined.3 = or i1"
    ) == std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_mixed_parent_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_mixed_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_mixed_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ir,
        ".combined.2 = or i1"
    ) == 1);
    assert(fixed_array_three_runtime_mixed_ir.find(
        ".combined.3 = or i1"
    ) == std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_mixed_ancestor_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_mixed_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_mixed_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_three_runtime_mixed_ancestor_ir,
        ".combined.2 = or i1"
    ) == 1);
    assert(fixed_array_three_runtime_mixed_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_different_members_parent_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_different_members_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures /
         "fixed_array_two_runtime_different_members_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ir,
        "define void @__orison_member_cleanup.Item.except.left(ptr %value)"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ir,
        "define void @__orison_member_cleanup.Item.except.right(ptr %value)"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(fixed_array_two_runtime_different_members_ir.find(
        ".combined.1 = or i1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_two_runtime_different_members_ancestor_reinitialization_run.or"
    );
    auto fixed_array_two_runtime_different_members_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures /
         "fixed_array_two_runtime_different_members_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.left(ptr %"
    ) == 1);
    assert(occurrence_count(
        fixed_array_two_runtime_different_members_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(fixed_array_two_runtime_different_members_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_runtime_element_and_member_parent_reinitialization_run.or"
    );
    auto fixed_array_runtime_element_and_member_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_runtime_element_and_member_parent_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_runtime_element_and_member_ir,
        "define void @__orison_member_cleanup.Item.except.right(ptr %value)"
    ) == 1);
    assert(fixed_array_runtime_element_and_member_ir.find(
        "call void @__orison_member_cleanup.Item.except.right(ptr %tmp17)"
    ) != std::string::npos);
    assert(fixed_array_runtime_element_and_member_ir.find(
        "%items.runtime_cleanup.skip_moved.combined.1 = or i1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_runtime_member_and_element_parent_reinitialization_run.or"
    );
    auto fixed_array_runtime_member_and_element_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_runtime_member_and_element_parent_reinitialization_run.or").string()
    );
    assert(fixed_array_runtime_member_and_element_ir.find(
        "call void @__orison_member_cleanup.Item.except.right(ptr %tmp11)"
    ) != std::string::npos);
    assert(fixed_array_runtime_member_and_element_ir.find(
        "%items.runtime_cleanup.skip_moved.combined.1 = or i1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_runtime_element_and_member_ancestor_reinitialization_run.or"
    );
    auto fixed_array_runtime_element_and_member_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures /
         "fixed_array_runtime_element_and_member_ancestor_reinitialization_run.or").string()
    );
    assert(occurrence_count(
        fixed_array_runtime_element_and_member_ancestor_ir,
        "call void @__orison_member_cleanup.Item.except.right(ptr %"
    ) == 1);
    assert(fixed_array_runtime_element_and_member_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert(fixed_array_runtime_element_and_member_ancestor_ir.find(
        "%box.items.runtime_cleanup.skip_moved.combined.1 = or i1"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_elements_parent_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_elements_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_elements_parent_reinitialization_run.or").string()
    );
    assert(fixed_array_three_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.2 = icmp eq i64"
    ) != std::string::npos);
    assert(fixed_array_three_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.combined.2 = or i1"
    ) != std::string::npos);
    assert(fixed_array_three_runtime_elements_ir.find(
        "%items.runtime_cleanup.skip_moved.3"
    ) == std::string::npos);
    assert(fixed_array_three_runtime_elements_ir.find(
        "call void @__orison_owned_cleanup.Item"
    ) != std::string::npos);
    assert(fixed_array_three_runtime_elements_ir.find(
        "store [4 x %record.Item] %tmp"
    ) != std::string::npos);
    assert_cli_run_fixture_success(
        executable,
        fixtures / "fixed_array_three_runtime_elements_ancestor_reinitialization_run.or"
    );
    auto fixed_array_three_runtime_elements_ancestor_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        (fixtures / "fixed_array_three_runtime_elements_ancestor_reinitialization_run.or").string()
    );
    assert(fixed_array_three_runtime_elements_ancestor_ir.find(
        "%box.items.runtime_cleanup.skip_moved.combined.2 = or i1"
    ) != std::string::npos);
    assert(fixed_array_three_runtime_elements_ancestor_ir.find(
        "%box.marker.dynamic_array_reassign_cleanup"
    ) != std::string::npos);
    assert(fixed_array_three_runtime_elements_ancestor_ir.find(
        "store %record.Box %tmp"
    ) != std::string::npos);
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures /
            "fixed_array_three_runtime_elements_repeated_index_parent_reinitialization_rejected.or",
        "use after move: items[repeated_index]"
    );
    assert_cli_emit_llvm_existing_fixture_failure(
        executable,
        fixtures / "aggregate_owned_projection_moved_field_read_rejected.or",
        "use after move: box.child"
    );
    assert_cli_dynamic_array_owned_result_fixture_full_production_success(
        executable,
        fixtures / "dynamic_array_receiver_append_missing_drop.or",
        smoke_temp_root / "dynamic_array_receiver_append_missing_drop"
    );
    }

    if (run_mode("core")) {
    auto while_switch_loop_control_path =
        fixtures / "while_switch_loop_control_run.or";
    assert_cli_run_fixture_success(executable, while_switch_loop_control_path);
    auto while_switch_loop_control_ir = read_command_output(
        executable.string() + " --emit-llvm " + while_switch_loop_control_path.string()
    );
    assert(while_switch_loop_control_ir.find("while.condition.") != std::string::npos);
    assert(while_switch_loop_control_ir.find("switch i32") != std::string::npos);
    assert(while_switch_loop_control_ir.find("br label %while.condition.") != std::string::npos);
    assert(while_switch_loop_control_ir.find("br label %while.exit.") != std::string::npos);

    auto loop_helper_call_condition_path =
        fixtures / "loop_helper_call_condition_run.or";
    assert_cli_run_fixture_success(executable, loop_helper_call_condition_path);
    auto loop_helper_call_condition_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_helper_call_condition_path.string()
    );
    auto helper_while_function = loop_helper_call_condition_ir.find("define i32 @count_while");
    auto helper_while_condition = loop_helper_call_condition_ir.find(
        "while.condition.0:",
        helper_while_function
    );
    auto helper_while_call = loop_helper_call_condition_ir.find(
        "call i1 @below(i32",
        helper_while_condition
    );
    auto helper_while_branch = loop_helper_call_condition_ir.find(
        "br i1",
        helper_while_call
    );
    auto helper_repeat_function = loop_helper_call_condition_ir.find("define i32 @count_repeat");
    auto helper_repeat_body = loop_helper_call_condition_ir.find(
        "repeat.body.0:",
        helper_repeat_function
    );
    auto helper_repeat_condition = loop_helper_call_condition_ir.find(
        "repeat.condition.0:",
        helper_repeat_body
    );
    auto helper_repeat_call = loop_helper_call_condition_ir.find(
        "call i1 @below(i32",
        helper_repeat_condition
    );
    auto helper_repeat_branch = loop_helper_call_condition_ir.find(
        "br i1",
        helper_repeat_call
    );
    assert(helper_while_function != std::string::npos);
    assert(helper_while_condition != std::string::npos);
    assert(helper_while_call != std::string::npos);
    assert(helper_while_branch != std::string::npos);
    assert(helper_while_condition < helper_while_call);
    assert(helper_while_call < helper_while_branch);
    assert(helper_while_branch < helper_repeat_function);
    assert(helper_repeat_function != std::string::npos);
    assert(helper_repeat_body != std::string::npos);
    assert(helper_repeat_condition != std::string::npos);
    assert(helper_repeat_call != std::string::npos);
    assert(helper_repeat_branch != std::string::npos);
    assert(helper_repeat_body < helper_repeat_condition);
    assert(helper_repeat_condition < helper_repeat_call);
    assert(helper_repeat_call < helper_repeat_branch);

    auto loop_short_circuit_helper_condition_path =
        fixtures / "loop_short_circuit_helper_condition_run.or";
    assert_cli_run_fixture_success(executable, loop_short_circuit_helper_condition_path);
    auto loop_short_circuit_helper_condition_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_short_circuit_helper_condition_path.string()
    );
    auto while_and_start = loop_short_circuit_helper_condition_ir.find("define i32 @count_while_and");
    auto repeat_and_start = loop_short_circuit_helper_condition_ir.find("define i32 @count_repeat_and");
    auto while_or_start = loop_short_circuit_helper_condition_ir.find("define i32 @count_while_or");
    auto repeat_or_start = loop_short_circuit_helper_condition_ir.find("define i32 @count_repeat_or");
    auto short_circuit_main_start = loop_short_circuit_helper_condition_ir.find("define i32 @main");
    assert(while_and_start != std::string::npos);
    assert(repeat_and_start != std::string::npos);
    assert(while_or_start != std::string::npos);
    assert(repeat_or_start != std::string::npos);
    assert(short_circuit_main_start != std::string::npos);
    assert(while_and_start < repeat_and_start);
    assert(repeat_and_start < while_or_start);
    assert(while_or_start < repeat_or_start);
    assert(repeat_or_start < short_circuit_main_start);

    auto while_and_ir = loop_short_circuit_helper_condition_ir.substr(
        while_and_start,
        repeat_and_start - while_and_start
    );
    assert(while_and_ir.find("while.condition.0:") != std::string::npos);
    assert(while_and_ir.find("logical.and.rhs.1:") != std::string::npos);
    assert(while_and_ir.find("call i1 @below(i32") != std::string::npos);
    assert(while_and_ir.find("phi i1 [0, %while.condition.0]") != std::string::npos);
    assert(while_and_ir.find("label %while.body.0, label %while.exit.0") != std::string::npos);

    auto repeat_and_ir = loop_short_circuit_helper_condition_ir.substr(
        repeat_and_start,
        while_or_start - repeat_and_start
    );
    assert(repeat_and_ir.find("repeat.condition.0:") != std::string::npos);
    assert(repeat_and_ir.find("logical.and.rhs.1:") != std::string::npos);
    assert(repeat_and_ir.find("call i1 @below(i32") != std::string::npos);
    assert(repeat_and_ir.find("phi i1 [0, %repeat.condition.0]") != std::string::npos);
    assert(repeat_and_ir.find("label %repeat.body.0, label %repeat.exit.0") != std::string::npos);

    auto while_or_ir = loop_short_circuit_helper_condition_ir.substr(
        while_or_start,
        repeat_or_start - while_or_start
    );
    assert(while_or_ir.find("while.condition.0:") != std::string::npos);
    assert(while_or_ir.find("logical.or.rhs.1:") != std::string::npos);
    assert(while_or_ir.find("call i1 @below(i32") != std::string::npos);
    assert(while_or_ir.find("phi i1 [1, %while.condition.0]") != std::string::npos);
    assert(while_or_ir.find("label %while.body.0, label %while.exit.0") != std::string::npos);

    auto repeat_or_ir = loop_short_circuit_helper_condition_ir.substr(
        repeat_or_start,
        short_circuit_main_start - repeat_or_start
    );
    assert(repeat_or_ir.find("repeat.condition.0:") != std::string::npos);
    assert(repeat_or_ir.find("logical.or.rhs.1:") != std::string::npos);
    assert(repeat_or_ir.find("call i1 @below(i32") != std::string::npos);
    assert(repeat_or_ir.find("phi i1 [1, %repeat.condition.0]") != std::string::npos);
    assert(repeat_or_ir.find("label %repeat.body.0, label %repeat.exit.0") != std::string::npos);

    auto repeat_negated_helper_condition_path =
        fixtures / "repeat_negated_helper_condition_run.or";
    assert_cli_run_fixture_success(executable, repeat_negated_helper_condition_path);
    auto repeat_negated_helper_condition_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_negated_helper_condition_path.string()
    );
    auto negated_repeat_function = repeat_negated_helper_condition_ir.find("define i32 @poll");
    auto negated_repeat_body = repeat_negated_helper_condition_ir.find(
        "repeat.body.0:",
        negated_repeat_function
    );
    auto negated_repeat_condition = repeat_negated_helper_condition_ir.find(
        "repeat.condition.0:",
        negated_repeat_body
    );
    auto negated_repeat_call = repeat_negated_helper_condition_ir.find(
        "call i1 @ready(i32",
        negated_repeat_condition
    );
    auto negated_repeat_not = repeat_negated_helper_condition_ir.find(
        "xor i1",
        negated_repeat_call
    );
    auto negated_repeat_branch = repeat_negated_helper_condition_ir.find(
        "label %repeat.body.0, label %repeat.exit.0",
        negated_repeat_not
    );
    assert(negated_repeat_function != std::string::npos);
    assert(negated_repeat_body != std::string::npos);
    assert(negated_repeat_condition != std::string::npos);
    assert(negated_repeat_call != std::string::npos);
    assert(negated_repeat_not != std::string::npos);
    assert(negated_repeat_branch != std::string::npos);
    assert(negated_repeat_body < negated_repeat_condition);
    assert(negated_repeat_condition < negated_repeat_call);
    assert(negated_repeat_call < negated_repeat_not);
    assert(negated_repeat_not < negated_repeat_branch);

    auto while_early_return_path = fixtures / "while_early_return_run.or";
    assert_cli_run_fixture_success(executable, while_early_return_path);
    auto while_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + while_early_return_path.string()
    );
    assert(while_early_return_ir.find("define i32 @find_or_count") != std::string::npos);
    assert(while_early_return_ir.find("while.condition.") != std::string::npos);
    assert(while_early_return_ir.find("ret i32 %tmp") != std::string::npos);
    assert(while_early_return_ir.find("while.exit.") != std::string::npos);

    auto repeat_early_return_path = fixtures / "repeat_early_return_run.or";
    assert_cli_run_fixture_success(executable, repeat_early_return_path);
    auto repeat_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_early_return_path.string()
    );
    assert(repeat_early_return_ir.find("define i32 @find_or_count") != std::string::npos);
    assert(repeat_early_return_ir.find("repeat.body.") != std::string::npos);
    assert(repeat_early_return_ir.find("repeat.condition.") != std::string::npos);
    assert(repeat_early_return_ir.find("ret i32 %tmp") != std::string::npos);

    auto repeat_full_return_path = fixtures / "repeat_full_return_run.or";
    assert_cli_run_fixture_success(executable, repeat_full_return_path);
    auto repeat_full_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_full_return_path.string()
    );
    auto repeat_full_return_function =
        repeat_full_return_ir.find("define void @return_from_repeat");
    auto repeat_full_return_switch = repeat_full_return_ir.find(
        "define void @return_from_repeat_switch",
        repeat_full_return_function
    );
    assert(repeat_full_return_function != std::string::npos);
    assert(repeat_full_return_switch != std::string::npos);
    auto repeat_full_return_function_ir = repeat_full_return_ir.substr(
        repeat_full_return_function,
        repeat_full_return_switch - repeat_full_return_function
    );
    assert(repeat_full_return_function_ir.find("repeat.body.") != std::string::npos);
    assert(repeat_full_return_function_ir.find("ret void") != std::string::npos);
    assert(repeat_full_return_function_ir.find("repeat.condition.") == std::string::npos);
    assert(repeat_full_return_function_ir.find("repeat.exit.") == std::string::npos);
    auto repeat_full_return_main = repeat_full_return_ir.find(
        "define i32 @main",
        repeat_full_return_switch
    );
    assert(repeat_full_return_main != std::string::npos);
    auto repeat_full_return_switch_ir = repeat_full_return_ir.substr(
        repeat_full_return_switch,
        repeat_full_return_main - repeat_full_return_switch
    );
    assert(repeat_full_return_switch_ir.find("repeat.body.") != std::string::npos);
    assert(repeat_full_return_switch_ir.find("ret void") != std::string::npos);
    assert(repeat_full_return_switch_ir.find("repeat.condition.") == std::string::npos);
    assert(repeat_full_return_switch_ir.find("repeat.exit.") == std::string::npos);

    auto repeat_final_return_path = fixtures / "repeat_final_return_run.or";
    assert_cli_run_fixture_success(executable, repeat_final_return_path);
    auto repeat_final_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_final_return_path.string()
    );
    auto repeat_final_choose = repeat_final_return_ir.find("define i32 @choose");
    auto repeat_final_classify = repeat_final_return_ir.find(
        "define i32 @classify",
        repeat_final_choose
    );
    assert(repeat_final_choose != std::string::npos);
    assert(repeat_final_classify != std::string::npos);
    auto repeat_final_choose_ir = repeat_final_return_ir.substr(
        repeat_final_choose,
        repeat_final_classify - repeat_final_choose
    );
    assert(repeat_final_choose_ir.find("ret i32 11") != std::string::npos);
    assert(repeat_final_choose_ir.find("ret i32 12") != std::string::npos);
    assert(repeat_final_choose_ir.find("repeat.condition.") == std::string::npos);
    assert(repeat_final_choose_ir.find("repeat.exit.") == std::string::npos);
    auto repeat_final_main = repeat_final_return_ir.find(
        "define i32 @main",
        repeat_final_classify
    );
    assert(repeat_final_main != std::string::npos);
    auto repeat_final_classify_ir = repeat_final_return_ir.substr(
        repeat_final_classify,
        repeat_final_main - repeat_final_classify
    );
    assert(repeat_final_classify_ir.find("ret i32 21") != std::string::npos);
    assert(repeat_final_classify_ir.find("ret i32 22") != std::string::npos);
    assert(repeat_final_classify_ir.find("repeat.condition.") == std::string::npos);
    assert(repeat_final_classify_ir.find("repeat.exit.") == std::string::npos);
    assert_cli_emit_llvm_existing_fixture_short_failure(
        executable,
        fixtures / "repeat_final_fallthrough_rejected.or",
        "final repeat statement in a non-Unit function must return from every path"
    );

    auto for_early_return_path = fixtures / "for_early_return_run.or";
    assert_cli_run_fixture_success(executable, for_early_return_path);
    auto for_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + for_early_return_path.string()
    );
    assert(for_early_return_ir.find("define i32 @find_in_array") != std::string::npos);
    assert(for_early_return_ir.find("define i32 @find_in_literal") != std::string::npos);
    assert(for_early_return_ir.find("for.iteration.") != std::string::npos);
    assert(for_early_return_ir.find("for.exit.") != std::string::npos);
    assert(for_early_return_ir.find("ret i32 %tmp") != std::string::npos);

    auto nested_loop_early_return_path = fixtures / "nested_loop_early_return_run.or";
    assert_cli_run_fixture_success(executable, nested_loop_early_return_path);
    auto nested_loop_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + nested_loop_early_return_path.string()
    );
    assert(nested_loop_early_return_ir.find("define i32 @while_repeat") != std::string::npos);
    assert(nested_loop_early_return_ir.find("define i32 @while_for") != std::string::npos);
    assert(nested_loop_early_return_ir.find("define i32 @repeat_while") != std::string::npos);
    assert(nested_loop_early_return_ir.find("define i32 @for_while") != std::string::npos);
    assert(nested_loop_early_return_ir.find("while.condition.") != std::string::npos);
    assert(nested_loop_early_return_ir.find("repeat.body.") != std::string::npos);
    assert(nested_loop_early_return_ir.find("for.iteration.") != std::string::npos);
    assert(nested_loop_early_return_ir.find("ret i32 12") != std::string::npos);
    assert(nested_loop_early_return_ir.find("ret i32 21") != std::string::npos);
    assert(nested_loop_early_return_ir.find("ret i32 31") != std::string::npos);
    assert(nested_loop_early_return_ir.find("ret i32 41") != std::string::npos);

    auto nested_loop_control_targets_path = fixtures / "nested_loop_control_targets_run.or";
    assert_cli_run_fixture_success(executable, nested_loop_control_targets_path);
    auto nested_loop_control_targets_ir = read_command_output(
        executable.string() + " --emit-llvm " + nested_loop_control_targets_path.string()
    );
    auto while_repeat_control = nested_loop_control_targets_ir.find("define i32 @while_repeat");
    auto while_for_control = nested_loop_control_targets_ir.find(
        "define i32 @while_for",
        while_repeat_control
    );
    auto repeat_while_control = nested_loop_control_targets_ir.find(
        "define i32 @repeat_while",
        while_for_control
    );
    auto repeat_for_control = nested_loop_control_targets_ir.find(
        "define i32 @repeat_for",
        repeat_while_control
    );
    auto for_while_control = nested_loop_control_targets_ir.find(
        "define i32 @for_while",
        repeat_for_control
    );
    auto for_repeat_control = nested_loop_control_targets_ir.find(
        "define i32 @for_repeat",
        for_while_control
    );
    auto nested_loop_control_main = nested_loop_control_targets_ir.find(
        "define i32 @main",
        for_repeat_control
    );
    assert(while_repeat_control != std::string::npos);
    assert(while_for_control != std::string::npos);
    assert(repeat_while_control != std::string::npos);
    assert(repeat_for_control != std::string::npos);
    assert(for_while_control != std::string::npos);
    assert(for_repeat_control != std::string::npos);
    assert(nested_loop_control_main != std::string::npos);
    auto while_repeat_control_ir = nested_loop_control_targets_ir.substr(
        while_repeat_control,
        while_for_control - while_repeat_control
    );
    auto while_for_control_ir = nested_loop_control_targets_ir.substr(
        while_for_control,
        repeat_while_control - while_for_control
    );
    auto repeat_while_control_ir = nested_loop_control_targets_ir.substr(
        repeat_while_control,
        repeat_for_control - repeat_while_control
    );
    auto repeat_for_control_ir = nested_loop_control_targets_ir.substr(
        repeat_for_control,
        for_while_control - repeat_for_control
    );
    auto for_while_control_ir = nested_loop_control_targets_ir.substr(
        for_while_control,
        for_repeat_control - for_while_control
    );
    auto for_repeat_control_ir = nested_loop_control_targets_ir.substr(
        for_repeat_control,
        nested_loop_control_main - for_repeat_control
    );
    assert(while_repeat_control_ir.find("br label %repeat.condition.1") != std::string::npos);
    assert(while_repeat_control_ir.find("br label %repeat.exit.1") != std::string::npos);
    assert(while_for_control_ir.find("br label %for.iteration.1.1") != std::string::npos);
    assert(while_for_control_ir.find("br label %for.exit.1") != std::string::npos);
    assert(repeat_while_control_ir.find("br label %while.condition.1") != std::string::npos);
    assert(repeat_while_control_ir.find("br label %while.exit.1") != std::string::npos);
    assert(repeat_for_control_ir.find("br label %for.iteration.1.1") != std::string::npos);
    assert(repeat_for_control_ir.find("br label %for.exit.1") != std::string::npos);
    assert(for_while_control_ir.find("br label %while.condition.1") != std::string::npos);
    assert(for_while_control_ir.find("br label %while.exit.1") != std::string::npos);
    assert(for_repeat_control_ir.find("br label %repeat.condition.1") != std::string::npos);
    assert(for_repeat_control_ir.find("br label %repeat.exit.1") != std::string::npos);

    auto loop_guard_early_return_path = fixtures / "loop_guard_early_return_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_early_return_path);
    auto loop_guard_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_early_return_path.string()
    );
    auto while_guard_function = loop_guard_early_return_ir.find("define i32 @from_while");
    auto repeat_guard_function = loop_guard_early_return_ir.find(
        "define i32 @from_repeat",
        while_guard_function
    );
    auto for_guard_function = loop_guard_early_return_ir.find(
        "define i32 @from_for",
        repeat_guard_function
    );
    auto loop_guard_main = loop_guard_early_return_ir.find(
        "define i32 @main",
        for_guard_function
    );
    assert(while_guard_function != std::string::npos);
    assert(repeat_guard_function != std::string::npos);
    assert(for_guard_function != std::string::npos);
    assert(loop_guard_main != std::string::npos);
    auto while_guard_ir = loop_guard_early_return_ir.substr(
        while_guard_function,
        repeat_guard_function - while_guard_function
    );
    auto repeat_guard_ir = loop_guard_early_return_ir.substr(
        repeat_guard_function,
        for_guard_function - repeat_guard_function
    );
    auto for_guard_ir = loop_guard_early_return_ir.substr(
        for_guard_function,
        loop_guard_main - for_guard_function
    );
    auto while_guard_failure = while_guard_ir.find("guard.failure.");
    auto while_guard_return = while_guard_ir.find("ret i32 %tmp", while_guard_failure);
    auto while_guard_merge = while_guard_ir.find("guard.merge.", while_guard_return);
    assert(while_guard_failure != std::string::npos);
    assert(while_guard_return != std::string::npos);
    assert(while_guard_merge != std::string::npos);
    assert(while_guard_return < while_guard_merge);
    assert(repeat_guard_ir.find("guard.failure.") != std::string::npos);
    assert(repeat_guard_ir.find("guard.merge.") != std::string::npos);
    assert(repeat_guard_ir.find("br label %repeat.condition.") != std::string::npos);
    assert(for_guard_ir.find("guard.failure.") != std::string::npos);
    assert(for_guard_ir.find("guard.merge.") != std::string::npos);
    assert(for_guard_ir.find("br label %for.iteration.") != std::string::npos);

    auto loop_guard_nested_defer_path = fixtures / "loop_guard_nested_defer_run.or";
    auto loop_guard_nested_defer_output = read_command_output(
        executable.string() + " run " + loop_guard_nested_defer_path.string()
    );
    assert(
        loop_guard_nested_defer_output ==
        "while body cleanup\n"
        "while guard cleanup\n"
        "while body cleanup\n"
        "while body cleanup\n"
        "while body cleanup\n"
        "repeat body cleanup\n"
        "repeat guard cleanup\n"
        "repeat body cleanup\n"
        "repeat body cleanup\n"
        "repeat body cleanup\n"
        "for body cleanup\n"
        "for guard cleanup\n"
        "for body cleanup\n"
        "for body cleanup\n"
        "for body cleanup\n"
    );
    auto loop_guard_nested_defer_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_nested_defer_path.string()
    );
    auto while_guard_defer_function = loop_guard_nested_defer_ir.find("define i32 @from_while");
    auto repeat_guard_defer_function = loop_guard_nested_defer_ir.find(
        "define i32 @from_repeat",
        while_guard_defer_function
    );
    auto for_guard_defer_function = loop_guard_nested_defer_ir.find(
        "define i32 @from_for",
        repeat_guard_defer_function
    );
    auto loop_guard_defer_main = loop_guard_nested_defer_ir.find(
        "define i32 @main",
        for_guard_defer_function
    );
    assert(while_guard_defer_function != std::string::npos);
    assert(repeat_guard_defer_function != std::string::npos);
    assert(for_guard_defer_function != std::string::npos);
    assert(loop_guard_defer_main != std::string::npos);
    auto while_guard_defer_ir = loop_guard_nested_defer_ir.substr(
        while_guard_defer_function,
        repeat_guard_defer_function - while_guard_defer_function
    );
    auto repeat_guard_defer_ir = loop_guard_nested_defer_ir.substr(
        repeat_guard_defer_function,
        for_guard_defer_function - repeat_guard_defer_function
    );
    auto for_guard_defer_ir = loop_guard_nested_defer_ir.substr(
        for_guard_defer_function,
        loop_guard_defer_main - for_guard_defer_function
    );
    auto while_guard_defer_failure = while_guard_defer_ir.find("guard.failure.");
    auto while_guard_defer_inner = while_guard_defer_ir.find("@printf(ptr @.str.1)", while_guard_defer_failure);
    auto while_guard_defer_outer = while_guard_defer_ir.find("@printf(ptr @.str.0)", while_guard_defer_inner);
    auto while_guard_defer_return = while_guard_defer_ir.find("ret i32 10", while_guard_defer_outer);
    assert(while_guard_defer_failure != std::string::npos);
    assert(while_guard_defer_inner != std::string::npos);
    assert(while_guard_defer_outer != std::string::npos);
    assert(while_guard_defer_return != std::string::npos);
    assert(while_guard_defer_inner < while_guard_defer_outer);
    assert(while_guard_defer_outer < while_guard_defer_return);
    auto repeat_guard_defer_failure = repeat_guard_defer_ir.find("guard.failure.");
    auto repeat_guard_defer_inner = repeat_guard_defer_ir.find("@printf(ptr @.str.3)", repeat_guard_defer_failure);
    auto repeat_guard_defer_outer = repeat_guard_defer_ir.find("@printf(ptr @.str.2)", repeat_guard_defer_inner);
    auto repeat_guard_defer_return = repeat_guard_defer_ir.find("ret i32 20", repeat_guard_defer_outer);
    assert(repeat_guard_defer_failure != std::string::npos);
    assert(repeat_guard_defer_inner != std::string::npos);
    assert(repeat_guard_defer_outer != std::string::npos);
    assert(repeat_guard_defer_return != std::string::npos);
    assert(repeat_guard_defer_inner < repeat_guard_defer_outer);
    assert(repeat_guard_defer_outer < repeat_guard_defer_return);
    auto for_guard_defer_failure = for_guard_defer_ir.find("guard.failure.");
    auto for_guard_defer_inner = for_guard_defer_ir.find("@printf(ptr @.str.5)", for_guard_defer_failure);
    auto for_guard_defer_outer = for_guard_defer_ir.find("@printf(ptr @.str.4)", for_guard_defer_inner);
    auto for_guard_defer_return = for_guard_defer_ir.find("ret i32 30", for_guard_defer_outer);
    assert(for_guard_defer_failure != std::string::npos);
    assert(for_guard_defer_inner != std::string::npos);
    assert(for_guard_defer_outer != std::string::npos);
    assert(for_guard_defer_return != std::string::npos);
    assert(for_guard_defer_inner < for_guard_defer_outer);
    assert(for_guard_defer_outer < for_guard_defer_return);

    auto loop_guard_dynamic_array_path = fixtures / "loop_guard_dynamic_array_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_dynamic_array_path);
    auto loop_guard_dynamic_array_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_dynamic_array_path.string()
    );
    auto while_guard_array_function = loop_guard_dynamic_array_ir.find(
        "define { ptr, i64, i64 } @from_while"
    );
    auto repeat_guard_array_function = loop_guard_dynamic_array_ir.find(
        "define { ptr, i64, i64 } @from_repeat",
        while_guard_array_function
    );
    auto for_guard_array_function = loop_guard_dynamic_array_ir.find(
        "define { ptr, i64, i64 } @from_for",
        repeat_guard_array_function
    );
    auto loop_guard_array_main = loop_guard_dynamic_array_ir.find(
        "define i32 @main",
        for_guard_array_function
    );
    assert(while_guard_array_function != std::string::npos);
    assert(repeat_guard_array_function != std::string::npos);
    assert(for_guard_array_function != std::string::npos);
    assert(loop_guard_array_main != std::string::npos);
    auto while_guard_array_ir = loop_guard_dynamic_array_ir.substr(
        while_guard_array_function,
        repeat_guard_array_function - while_guard_array_function
    );
    auto repeat_guard_array_ir = loop_guard_dynamic_array_ir.substr(
        repeat_guard_array_function,
        for_guard_array_function - repeat_guard_array_function
    );
    auto for_guard_array_ir = loop_guard_dynamic_array_ir.substr(
        for_guard_array_function,
        loop_guard_array_main - for_guard_array_function
    );
    for (auto const* function_ir : {&while_guard_array_ir, &repeat_guard_array_ir, &for_guard_array_ir}) {
        auto guard_cleanup = function_ir->find(
            "call void @__orison_dynamic_array_deallocate(ptr %guard_scratch.dynamic_array_cleanup"
        );
        auto failure_body_cleanup = function_ir->find(
            "call void @__orison_dynamic_array_deallocate(ptr %body_scratch.dynamic_array_cleanup",
            guard_cleanup
        );
        auto returned_descriptor = function_ir->find(
            "ret { ptr, i64, i64 }",
            failure_body_cleanup
        );
        auto success_body_cleanup = function_ir->find(
            "call void @__orison_dynamic_array_deallocate(ptr %body_scratch.dynamic_array_cleanup",
            returned_descriptor
        );
        assert(guard_cleanup != std::string::npos);
        assert(failure_body_cleanup != std::string::npos);
        assert(returned_descriptor != std::string::npos);
        assert(success_body_cleanup != std::string::npos);
        assert(guard_cleanup < failure_body_cleanup);
        assert(failure_body_cleanup < returned_descriptor);
        assert(function_ir->find("ptr %result.dynamic_array_cleanup") == std::string::npos);
    }
    auto loop_guard_array_main_ir = loop_guard_dynamic_array_ir.substr(loop_guard_array_main);
    for (auto const* owner : {
             "while_failed",
             "while_succeeded",
             "repeat_failed",
             "repeat_succeeded",
             "for_failed",
             "for_succeeded",
         }) {
        assert(
            loop_guard_array_main_ir.find(
                std::string {"ptr %"} + owner + ".dynamic_array_cleanup"
            ) != std::string::npos
        );
    }

    auto loop_guard_record_cleanup_path = fixtures / "loop_guard_record_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_record_cleanup_path);
    auto loop_guard_record_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_record_cleanup_path.string()
    );
    auto loop_guard_record_function = loop_guard_record_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_record_main = loop_guard_record_cleanup_ir.find(
        "define i32 @main",
        loop_guard_record_function
    );
    assert(loop_guard_record_function != std::string::npos);
    assert(loop_guard_record_main != std::string::npos);
    auto loop_guard_record_function_ir = loop_guard_record_cleanup_ir.substr(
        loop_guard_record_function,
        loop_guard_record_main - loop_guard_record_function
    );
    assert(
        loop_guard_record_function_ir.find(
            "call void @__orison_owned_cleanup.BufferBox"
        ) != std::string::npos
    );
    auto guard_record_cleanup = loop_guard_record_function_ir.find(
        "(ptr %guard_scratch.addr)"
    );
    auto failure_body_record_cleanup = loop_guard_record_function_ir.find(
        "(ptr %body_scratch.addr)",
        guard_record_cleanup
    );
    auto failure_record_return = loop_guard_record_function_ir.find(
        "ret i32",
        failure_body_record_cleanup
    );
    auto success_body_record_cleanup = loop_guard_record_function_ir.find(
        "(ptr %body_scratch.addr)",
        failure_record_return
    );
    auto success_record_backedge = loop_guard_record_function_ir.find(
        "br label %while.condition.",
        success_body_record_cleanup
    );
    assert(guard_record_cleanup != std::string::npos);
    assert(failure_body_record_cleanup != std::string::npos);
    assert(failure_record_return != std::string::npos);
    assert(success_body_record_cleanup != std::string::npos);
    assert(success_record_backedge != std::string::npos);
    assert(guard_record_cleanup < failure_body_record_cleanup);
    assert(failure_body_record_cleanup < failure_record_return);
    assert(success_body_record_cleanup < success_record_backedge);
    assert(
        loop_guard_record_function_ir.find("body_scratch.values.dynamic_array_cleanup") ==
        std::string::npos
    );
    assert(
        loop_guard_record_function_ir.find("guard_scratch.values.dynamic_array_cleanup") ==
        std::string::npos
    );

    auto loop_guard_choice_cleanup_path = fixtures / "loop_guard_choice_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_choice_cleanup_path);
    auto loop_guard_choice_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_choice_cleanup_path.string()
    );
    auto loop_guard_choice_function = loop_guard_choice_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_choice_main = loop_guard_choice_cleanup_ir.find(
        "define i32 @main",
        loop_guard_choice_function
    );
    assert(loop_guard_choice_function != std::string::npos);
    assert(loop_guard_choice_main != std::string::npos);
    auto loop_guard_choice_function_ir = loop_guard_choice_cleanup_ir.substr(
        loop_guard_choice_function,
        loop_guard_choice_main - loop_guard_choice_function
    );
    auto guard_choice_cleanup = loop_guard_choice_function_ir.find(
        "%guard_choice.choice_dynamic_array_cleanup"
    );
    auto guard_choice_deallocation = loop_guard_choice_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %guard_choice.Ready.values.choice_dynamic_array_cleanup",
        guard_choice_cleanup
    );
    auto failure_body_choice_cleanup = loop_guard_choice_function_ir.find(
        "%body_choice.choice_dynamic_array_cleanup",
        guard_choice_deallocation
    );
    auto failure_body_choice_deallocation = loop_guard_choice_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %body_choice.Ready.values.choice_dynamic_array_cleanup",
        failure_body_choice_cleanup
    );
    auto failure_choice_return = loop_guard_choice_function_ir.find(
        "ret i32",
        failure_body_choice_deallocation
    );
    auto success_body_choice_cleanup = loop_guard_choice_function_ir.find(
        "%body_choice.choice_dynamic_array_cleanup",
        failure_choice_return
    );
    auto success_body_choice_deallocation = loop_guard_choice_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %body_choice.Ready.values.choice_dynamic_array_cleanup",
        success_body_choice_cleanup
    );
    auto success_choice_backedge = loop_guard_choice_function_ir.find(
        "br label %while.condition.",
        success_body_choice_deallocation
    );
    assert(guard_choice_cleanup != std::string::npos);
    assert(guard_choice_deallocation != std::string::npos);
    assert(failure_body_choice_cleanup != std::string::npos);
    assert(failure_body_choice_deallocation != std::string::npos);
    assert(failure_choice_return != std::string::npos);
    assert(success_body_choice_cleanup != std::string::npos);
    assert(success_body_choice_deallocation != std::string::npos);
    assert(success_choice_backedge != std::string::npos);
    assert(guard_choice_cleanup < guard_choice_deallocation);
    assert(guard_choice_deallocation < failure_body_choice_cleanup);
    assert(failure_body_choice_cleanup < failure_body_choice_deallocation);
    assert(failure_body_choice_deallocation < failure_choice_return);
    assert(success_body_choice_cleanup < success_body_choice_deallocation);
    assert(success_body_choice_deallocation < success_choice_backedge);

    auto loop_guard_maybe_cleanup_path = fixtures / "loop_guard_maybe_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_maybe_cleanup_path);
    auto loop_guard_maybe_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_maybe_cleanup_path.string()
    );
    auto loop_guard_maybe_function = loop_guard_maybe_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_maybe_main = loop_guard_maybe_cleanup_ir.find(
        "define i32 @main",
        loop_guard_maybe_function
    );
    assert(loop_guard_maybe_function != std::string::npos);
    assert(loop_guard_maybe_main != std::string::npos);
    auto loop_guard_maybe_function_ir = loop_guard_maybe_cleanup_ir.substr(
        loop_guard_maybe_function,
        loop_guard_maybe_main - loop_guard_maybe_function
    );
    auto guard_maybe_cleanup = loop_guard_maybe_function_ir.find(
        "%guard_maybe.maybe_dynamic_array_cleanup"
    );
    auto guard_maybe_deallocation = loop_guard_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_maybe.Some.value.maybe_dynamic_array_cleanup",
        guard_maybe_cleanup
    );
    auto failure_body_maybe_cleanup = loop_guard_maybe_function_ir.find(
        "%body_maybe.maybe_dynamic_array_cleanup",
        guard_maybe_deallocation
    );
    auto failure_body_maybe_deallocation = loop_guard_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_maybe.Some.value.maybe_dynamic_array_cleanup",
        failure_body_maybe_cleanup
    );
    auto failure_maybe_return = loop_guard_maybe_function_ir.find(
        "ret i32",
        failure_body_maybe_deallocation
    );
    auto success_body_maybe_cleanup = loop_guard_maybe_function_ir.find(
        "%body_maybe.maybe_dynamic_array_cleanup",
        failure_maybe_return
    );
    auto success_body_maybe_deallocation = loop_guard_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_maybe.Some.value.maybe_dynamic_array_cleanup",
        success_body_maybe_cleanup
    );
    auto success_maybe_backedge = loop_guard_maybe_function_ir.find(
        "br label %while.condition.",
        success_body_maybe_deallocation
    );
    assert(guard_maybe_cleanup != std::string::npos);
    assert(guard_maybe_deallocation != std::string::npos);
    assert(failure_body_maybe_cleanup != std::string::npos);
    assert(failure_body_maybe_deallocation != std::string::npos);
    assert(failure_maybe_return != std::string::npos);
    assert(success_body_maybe_cleanup != std::string::npos);
    assert(success_body_maybe_deallocation != std::string::npos);
    assert(success_maybe_backedge != std::string::npos);
    assert(guard_maybe_cleanup < guard_maybe_deallocation);
    assert(guard_maybe_deallocation < failure_body_maybe_cleanup);
    assert(failure_body_maybe_cleanup < failure_body_maybe_deallocation);
    assert(failure_body_maybe_deallocation < failure_maybe_return);
    assert(success_body_maybe_cleanup < success_body_maybe_deallocation);
    assert(success_body_maybe_deallocation < success_maybe_backedge);
    assert(
        loop_guard_maybe_function_ir.find("body_values.dynamic_array_cleanup") ==
        std::string::npos
    );
    assert(
        loop_guard_maybe_function_ir.find("guard_values.dynamic_array_cleanup") ==
        std::string::npos
    );

    auto loop_guard_fixed_array_cleanup_path =
        fixtures / "loop_guard_fixed_array_record_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_fixed_array_cleanup_path);
    auto loop_guard_fixed_array_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_fixed_array_cleanup_path.string()
    );
    auto loop_guard_fixed_array_function = loop_guard_fixed_array_cleanup_ir.find(
        "define i32 @inspect"
    );
    auto loop_guard_fixed_array_main = loop_guard_fixed_array_cleanup_ir.find(
        "define i32 @main",
        loop_guard_fixed_array_function
    );
    assert(loop_guard_fixed_array_function != std::string::npos);
    assert(loop_guard_fixed_array_main != std::string::npos);
    auto loop_guard_fixed_array_function_ir = loop_guard_fixed_array_cleanup_ir.substr(
        loop_guard_fixed_array_function,
        loop_guard_fixed_array_main - loop_guard_fixed_array_function
    );
    auto guard_array_element0_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_boxes.element0.values.dynamic_array_cleanup"
    );
    auto guard_array_element1_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_boxes.element1.values.dynamic_array_cleanup",
        guard_array_element0_cleanup
    );
    auto failure_body_array_element0_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_boxes.element0.values.dynamic_array_cleanup",
        guard_array_element1_cleanup
    );
    auto failure_body_array_element1_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_boxes.element1.values.dynamic_array_cleanup",
        failure_body_array_element0_cleanup
    );
    auto failure_fixed_array_return = loop_guard_fixed_array_function_ir.find(
        "ret i32",
        failure_body_array_element1_cleanup
    );
    auto success_body_array_element0_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_boxes.element0.values.dynamic_array_cleanup",
        failure_fixed_array_return
    );
    auto success_body_array_element1_cleanup = loop_guard_fixed_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_boxes.element1.values.dynamic_array_cleanup",
        success_body_array_element0_cleanup
    );
    auto success_fixed_array_backedge = loop_guard_fixed_array_function_ir.find(
        "br label %while.condition.",
        success_body_array_element1_cleanup
    );
    assert(guard_array_element0_cleanup != std::string::npos);
    assert(guard_array_element1_cleanup != std::string::npos);
    assert(failure_body_array_element0_cleanup != std::string::npos);
    assert(failure_body_array_element1_cleanup != std::string::npos);
    assert(failure_fixed_array_return != std::string::npos);
    assert(success_body_array_element0_cleanup != std::string::npos);
    assert(success_body_array_element1_cleanup != std::string::npos);
    assert(success_fixed_array_backedge != std::string::npos);
    assert(guard_array_element0_cleanup < guard_array_element1_cleanup);
    assert(guard_array_element1_cleanup < failure_body_array_element0_cleanup);
    assert(failure_body_array_element0_cleanup < failure_body_array_element1_cleanup);
    assert(failure_body_array_element1_cleanup < failure_fixed_array_return);
    assert(success_body_array_element0_cleanup < success_body_array_element1_cleanup);
    assert(success_body_array_element1_cleanup < success_fixed_array_backedge);

    auto loop_guard_fixed_array_choice_cleanup_path =
        fixtures / "loop_guard_fixed_array_choice_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_fixed_array_choice_cleanup_path);
    auto loop_guard_fixed_array_choice_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        loop_guard_fixed_array_choice_cleanup_path.string()
    );
    assert(
        loop_guard_fixed_array_choice_cleanup_ir.find(
            "%BufferChoice.drop.Ready.is_active = icmp eq i32 %BufferChoice.drop.tag, 0"
        ) != std::string::npos
    );
    auto loop_guard_fixed_array_choice_function =
        loop_guard_fixed_array_choice_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_fixed_array_choice_main = loop_guard_fixed_array_choice_cleanup_ir.find(
        "define i32 @main",
        loop_guard_fixed_array_choice_function
    );
    assert(loop_guard_fixed_array_choice_function != std::string::npos);
    assert(loop_guard_fixed_array_choice_main != std::string::npos);
    auto loop_guard_fixed_array_choice_function_ir =
        loop_guard_fixed_array_choice_cleanup_ir.substr(
            loop_guard_fixed_array_choice_function,
            loop_guard_fixed_array_choice_main - loop_guard_fixed_array_choice_function
        );
    auto guard_choice_element0_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %guard_choices.owned_cleanup.element0"
    );
    auto guard_choice_element1_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %guard_choices.owned_cleanup.element1",
        guard_choice_element0_cleanup
    );
    auto failure_body_choice_element0_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %body_choices.owned_cleanup.element0",
        guard_choice_element1_cleanup
    );
    auto failure_body_choice_element1_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %body_choices.owned_cleanup.element1",
        failure_body_choice_element0_cleanup
    );
    auto failure_fixed_array_choice_return = loop_guard_fixed_array_choice_function_ir.find(
        "ret i32",
        failure_body_choice_element1_cleanup
    );
    auto success_body_choice_element0_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %body_choices.owned_cleanup.element0",
        failure_fixed_array_choice_return
    );
    auto success_body_choice_element1_cleanup = loop_guard_fixed_array_choice_function_ir.find(
        "call void @__orison_owned_cleanup.BufferChoice(ptr %body_choices.owned_cleanup.element1",
        success_body_choice_element0_cleanup
    );
    auto success_fixed_array_choice_backedge = loop_guard_fixed_array_choice_function_ir.find(
        "br label %while.condition.",
        success_body_choice_element1_cleanup
    );
    assert(guard_choice_element0_cleanup != std::string::npos);
    assert(guard_choice_element1_cleanup != std::string::npos);
    assert(failure_body_choice_element0_cleanup != std::string::npos);
    assert(failure_body_choice_element1_cleanup != std::string::npos);
    assert(failure_fixed_array_choice_return != std::string::npos);
    assert(success_body_choice_element0_cleanup != std::string::npos);
    assert(success_body_choice_element1_cleanup != std::string::npos);
    assert(success_fixed_array_choice_backedge != std::string::npos);
    assert(guard_choice_element0_cleanup < guard_choice_element1_cleanup);
    assert(guard_choice_element1_cleanup < failure_body_choice_element0_cleanup);
    assert(failure_body_choice_element0_cleanup < failure_body_choice_element1_cleanup);
    assert(failure_body_choice_element1_cleanup < failure_fixed_array_choice_return);
    assert(success_body_choice_element0_cleanup < success_body_choice_element1_cleanup);
    assert(success_body_choice_element1_cleanup < success_fixed_array_choice_backedge);
    auto loop_guard_fixed_array_choice_semantics = read_command_output(
        executable.string() + " --semantic-planned-drops " +
        loop_guard_fixed_array_choice_cleanup_path.string()
    );
    assert(
        loop_guard_fixed_array_choice_semantics.find(
            "for BufferChoice owner body_choices.element0"
        ) != std::string::npos
    );
    assert(
        loop_guard_fixed_array_choice_semantics.find(
            "for Array<BufferChoice, 2>"
        ) == std::string::npos
    );

    auto loop_guard_fixed_array_maybe_cleanup_path =
        fixtures / "loop_guard_fixed_array_maybe_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_fixed_array_maybe_cleanup_path);
    auto loop_guard_fixed_array_maybe_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        loop_guard_fixed_array_maybe_cleanup_path.string()
    );
    auto loop_guard_fixed_array_maybe_helper = loop_guard_fixed_array_maybe_cleanup_ir.find(
        "define [2 x { i1, { ptr, i64, i64 } }] @make_values"
    );
    auto loop_guard_fixed_array_maybe_function =
        loop_guard_fixed_array_maybe_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_fixed_array_maybe_main = loop_guard_fixed_array_maybe_cleanup_ir.find(
        "define i32 @main",
        loop_guard_fixed_array_maybe_function
    );
    assert(loop_guard_fixed_array_maybe_helper != std::string::npos);
    assert(loop_guard_fixed_array_maybe_function != std::string::npos);
    assert(loop_guard_fixed_array_maybe_main != std::string::npos);
    assert(loop_guard_fixed_array_maybe_helper < loop_guard_fixed_array_maybe_function);
    auto loop_guard_fixed_array_maybe_helper_ir = loop_guard_fixed_array_maybe_cleanup_ir.substr(
        loop_guard_fixed_array_maybe_helper,
        loop_guard_fixed_array_maybe_function - loop_guard_fixed_array_maybe_helper
    );
    assert(
        loop_guard_fixed_array_maybe_helper_ir.find(
            "ret [2 x { i1, { ptr, i64, i64 } }]"
        ) != std::string::npos
    );
    assert(
        loop_guard_fixed_array_maybe_helper_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    auto loop_guard_fixed_array_maybe_function_ir = loop_guard_fixed_array_maybe_cleanup_ir.substr(
        loop_guard_fixed_array_maybe_function,
        loop_guard_fixed_array_maybe_main - loop_guard_fixed_array_maybe_function
    );
    auto body_maybe_helper_call = loop_guard_fixed_array_maybe_function_ir.find(
        "call [2 x { i1, { ptr, i64, i64 } }] @make_values"
    );
    assert(body_maybe_helper_call != std::string::npos);
    auto guard_maybe_helper_call = loop_guard_fixed_array_maybe_function_ir.find(
        "call [2 x { i1, { ptr, i64, i64 } }] @make_values",
        body_maybe_helper_call + 1
    );
    auto guard_maybe_element0_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%guard_values.element0.maybe_dynamic_array_cleanup"
    );
    auto guard_maybe_element0_cleanup = loop_guard_fixed_array_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_values.element0.Some.value.maybe_dynamic_array_cleanup",
        guard_maybe_element0_presence
    );
    auto guard_maybe_element1_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%guard_values.element1.maybe_dynamic_array_cleanup",
        guard_maybe_element0_cleanup
    );
    auto failure_body_maybe_element0_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%body_values.element0.maybe_dynamic_array_cleanup",
        guard_maybe_element1_presence
    );
    auto failure_body_maybe_element0_cleanup = loop_guard_fixed_array_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_values.element0.Some.value.maybe_dynamic_array_cleanup",
        failure_body_maybe_element0_presence
    );
    auto failure_body_maybe_element1_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%body_values.element1.maybe_dynamic_array_cleanup",
        failure_body_maybe_element0_cleanup
    );
    auto failure_fixed_array_maybe_return = loop_guard_fixed_array_maybe_function_ir.find(
        "ret i32",
        failure_body_maybe_element1_presence
    );
    auto success_body_maybe_element0_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%body_values.element0.maybe_dynamic_array_cleanup",
        failure_fixed_array_maybe_return
    );
    auto success_body_maybe_element0_cleanup = loop_guard_fixed_array_maybe_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_values.element0.Some.value.maybe_dynamic_array_cleanup",
        success_body_maybe_element0_presence
    );
    auto success_body_maybe_element1_presence = loop_guard_fixed_array_maybe_function_ir.find(
        "%body_values.element1.maybe_dynamic_array_cleanup",
        success_body_maybe_element0_cleanup
    );
    auto success_fixed_array_maybe_backedge = loop_guard_fixed_array_maybe_function_ir.find(
        "br label %while.condition.",
        success_body_maybe_element1_presence
    );
    assert(guard_maybe_helper_call != std::string::npos);
    assert(guard_maybe_helper_call < guard_maybe_element0_presence);
    assert(guard_maybe_element0_presence != std::string::npos);
    assert(guard_maybe_element0_cleanup != std::string::npos);
    assert(guard_maybe_element1_presence != std::string::npos);
    assert(failure_body_maybe_element0_presence != std::string::npos);
    assert(failure_body_maybe_element0_cleanup != std::string::npos);
    assert(failure_body_maybe_element1_presence != std::string::npos);
    assert(failure_fixed_array_maybe_return != std::string::npos);
    assert(success_body_maybe_element0_presence != std::string::npos);
    assert(success_body_maybe_element0_cleanup != std::string::npos);
    assert(success_body_maybe_element1_presence != std::string::npos);
    assert(success_fixed_array_maybe_backedge != std::string::npos);
    assert(guard_maybe_element0_presence < guard_maybe_element0_cleanup);
    assert(guard_maybe_element0_cleanup < guard_maybe_element1_presence);
    assert(guard_maybe_element1_presence < failure_body_maybe_element0_presence);
    assert(failure_body_maybe_element0_presence < failure_body_maybe_element0_cleanup);
    assert(failure_body_maybe_element0_cleanup < failure_body_maybe_element1_presence);
    assert(failure_body_maybe_element1_presence < failure_fixed_array_maybe_return);
    assert(success_body_maybe_element0_presence < success_body_maybe_element0_cleanup);
    assert(success_body_maybe_element0_cleanup < success_body_maybe_element1_presence);
    assert(success_body_maybe_element1_presence < success_fixed_array_maybe_backedge);

    auto loop_guard_nested_conditional_cleanup_path =
        fixtures / "loop_guard_nested_fixed_array_conditional_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_nested_conditional_cleanup_path);
    auto loop_guard_nested_conditional_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        loop_guard_nested_conditional_cleanup_path.string()
    );
    auto loop_guard_nested_conditional_function =
        loop_guard_nested_conditional_cleanup_ir.find("define i32 @inspect");
    auto loop_guard_nested_conditional_main = loop_guard_nested_conditional_cleanup_ir.find(
        "define i32 @main",
        loop_guard_nested_conditional_function
    );
    assert(loop_guard_nested_conditional_function != std::string::npos);
    assert(loop_guard_nested_conditional_main != std::string::npos);
    auto loop_guard_nested_conditional_function_ir =
        loop_guard_nested_conditional_cleanup_ir.substr(
            loop_guard_nested_conditional_function,
            loop_guard_nested_conditional_main - loop_guard_nested_conditional_function
        );
    auto guard_nested_maybe_first = loop_guard_nested_conditional_function_ir.find(
        "%guard_maybes.element0.element0.maybe_dynamic_array_cleanup"
    );
    auto guard_nested_maybe_last = loop_guard_nested_conditional_function_ir.find(
        "%guard_maybes.element1.element1.maybe_dynamic_array_cleanup",
        guard_nested_maybe_first
    );
    auto guard_nested_choice_first = loop_guard_nested_conditional_function_ir.find(
        "@__orison_owned_cleanup.BufferChoice",
        guard_nested_maybe_last
    );
    auto guard_nested_choice_last = loop_guard_nested_conditional_function_ir.find(
        "%guard_choices.element1.nested_owned_cleanup.element1",
        guard_nested_choice_first
    );
    auto failure_body_nested_maybe_first = loop_guard_nested_conditional_function_ir.find(
        "%body_maybes.element0.element0.maybe_dynamic_array_cleanup",
        guard_nested_choice_last
    );
    auto failure_body_nested_maybe_last = loop_guard_nested_conditional_function_ir.find(
        "%body_maybes.element1.element1.maybe_dynamic_array_cleanup",
        failure_body_nested_maybe_first
    );
    auto failure_body_nested_choice_first = loop_guard_nested_conditional_function_ir.find(
        "@__orison_owned_cleanup.BufferChoice",
        failure_body_nested_maybe_last
    );
    auto failure_body_nested_choice_last = loop_guard_nested_conditional_function_ir.find(
        "%body_choices.element1.nested_owned_cleanup.element1",
        failure_body_nested_choice_first
    );
    auto failure_nested_conditional_return = loop_guard_nested_conditional_function_ir.find(
        "ret i32",
        failure_body_nested_choice_last
    );
    auto success_body_nested_maybe_first = loop_guard_nested_conditional_function_ir.find(
        "%body_maybes.element0.element0.maybe_dynamic_array_cleanup",
        failure_nested_conditional_return
    );
    auto success_body_nested_maybe_last = loop_guard_nested_conditional_function_ir.find(
        "%body_maybes.element1.element1.maybe_dynamic_array_cleanup",
        success_body_nested_maybe_first
    );
    auto success_body_nested_choice_first = loop_guard_nested_conditional_function_ir.find(
        "@__orison_owned_cleanup.BufferChoice",
        success_body_nested_maybe_last
    );
    auto success_body_nested_choice_last = loop_guard_nested_conditional_function_ir.find(
        "%body_choices.element1.nested_owned_cleanup.element1",
        success_body_nested_choice_first
    );
    auto success_nested_conditional_backedge = loop_guard_nested_conditional_function_ir.find(
        "br label %while.condition.",
        success_body_nested_choice_last
    );
    assert(guard_nested_maybe_first != std::string::npos);
    assert(guard_nested_maybe_last != std::string::npos);
    assert(guard_nested_choice_first != std::string::npos);
    assert(guard_nested_choice_last != std::string::npos);
    assert(failure_body_nested_maybe_first != std::string::npos);
    assert(failure_body_nested_maybe_last != std::string::npos);
    assert(failure_body_nested_choice_first != std::string::npos);
    assert(failure_body_nested_choice_last != std::string::npos);
    assert(failure_nested_conditional_return != std::string::npos);
    assert(success_body_nested_maybe_first != std::string::npos);
    assert(success_body_nested_maybe_last != std::string::npos);
    assert(success_body_nested_choice_first != std::string::npos);
    assert(success_body_nested_choice_last != std::string::npos);
    assert(success_nested_conditional_backedge != std::string::npos);
    assert(guard_nested_maybe_last < guard_nested_choice_first);
    assert(guard_nested_choice_last < failure_body_nested_maybe_first);
    assert(failure_body_nested_maybe_last < failure_body_nested_choice_first);
    assert(failure_body_nested_choice_last < failure_nested_conditional_return);
    assert(success_body_nested_maybe_last < success_body_nested_choice_first);
    assert(success_body_nested_choice_last < success_nested_conditional_backedge);
    auto loop_guard_nested_conditional_semantics = read_command_output(
        executable.string() + " --semantic-planned-drops " +
        loop_guard_nested_conditional_cleanup_path.string()
    );
    assert(
        loop_guard_nested_conditional_semantics.find(
            "for BufferChoice owner body_choices.element0.element0"
        ) != std::string::npos
    );

    auto loop_guard_nested_array_cleanup_path =
        fixtures / "loop_guard_nested_fixed_array_record_cleanup_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_nested_array_cleanup_path);
    auto loop_guard_nested_array_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_nested_array_cleanup_path.string()
    );
    auto loop_guard_nested_array_function = loop_guard_nested_array_cleanup_ir.find(
        "define i32 @inspect"
    );
    auto loop_guard_nested_array_main = loop_guard_nested_array_cleanup_ir.find(
        "define i32 @main",
        loop_guard_nested_array_function
    );
    assert(loop_guard_nested_array_function != std::string::npos);
    assert(loop_guard_nested_array_main != std::string::npos);
    auto loop_guard_nested_array_function_ir = loop_guard_nested_array_cleanup_ir.substr(
        loop_guard_nested_array_function,
        loop_guard_nested_array_main - loop_guard_nested_array_function
    );
    auto guard_rows_00_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_rows.element0.element0.values.dynamic_array_cleanup"
    );
    auto guard_rows_01_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_rows.element0.element1.values.dynamic_array_cleanup",
        guard_rows_00_cleanup
    );
    auto guard_rows_10_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_rows.element1.element0.values.dynamic_array_cleanup",
        guard_rows_01_cleanup
    );
    auto guard_rows_11_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%guard_rows.element1.element1.values.dynamic_array_cleanup",
        guard_rows_10_cleanup
    );
    auto failure_body_rows_00_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_rows.element0.element0.values.dynamic_array_cleanup",
        guard_rows_11_cleanup
    );
    auto failure_body_rows_11_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_rows.element1.element1.values.dynamic_array_cleanup",
        failure_body_rows_00_cleanup
    );
    auto failure_nested_array_return = loop_guard_nested_array_function_ir.find(
        "ret i32",
        failure_body_rows_11_cleanup
    );
    auto success_body_rows_00_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_rows.element0.element0.values.dynamic_array_cleanup",
        failure_nested_array_return
    );
    auto success_body_rows_11_cleanup = loop_guard_nested_array_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%body_rows.element1.element1.values.dynamic_array_cleanup",
        success_body_rows_00_cleanup
    );
    auto success_nested_array_backedge = loop_guard_nested_array_function_ir.find(
        "br label %while.condition.",
        success_body_rows_11_cleanup
    );
    assert(guard_rows_00_cleanup != std::string::npos);
    assert(guard_rows_01_cleanup != std::string::npos);
    assert(guard_rows_10_cleanup != std::string::npos);
    assert(guard_rows_11_cleanup != std::string::npos);
    assert(failure_body_rows_00_cleanup != std::string::npos);
    assert(failure_body_rows_11_cleanup != std::string::npos);
    assert(failure_nested_array_return != std::string::npos);
    assert(success_body_rows_00_cleanup != std::string::npos);
    assert(success_body_rows_11_cleanup != std::string::npos);
    assert(success_nested_array_backedge != std::string::npos);
    assert(guard_rows_00_cleanup < guard_rows_01_cleanup);
    assert(guard_rows_01_cleanup < guard_rows_10_cleanup);
    assert(guard_rows_10_cleanup < guard_rows_11_cleanup);
    assert(guard_rows_11_cleanup < failure_body_rows_00_cleanup);
    assert(failure_body_rows_00_cleanup < failure_body_rows_11_cleanup);
    assert(failure_body_rows_11_cleanup < failure_nested_array_return);
    assert(success_body_rows_00_cleanup < success_body_rows_11_cleanup);
    assert(success_body_rows_11_cleanup < success_nested_array_backedge);

    auto dynamic_for_guard_cleanup_path =
        fixtures / "dynamic_array_for_guard_cleanup_run.or";
    assert_cli_run_fixture_success(executable, dynamic_for_guard_cleanup_path);
    auto dynamic_for_guard_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + dynamic_for_guard_cleanup_path.string()
    );
    auto dynamic_for_guard_function = dynamic_for_guard_cleanup_ir.find(
        "define { ptr, i64, i64 } @find_or_finish"
    );
    auto dynamic_for_guard_main = dynamic_for_guard_cleanup_ir.find(
        "define i32 @main",
        dynamic_for_guard_function
    );
    assert(dynamic_for_guard_function != std::string::npos);
    assert(dynamic_for_guard_main != std::string::npos);
    auto dynamic_for_guard_function_ir = dynamic_for_guard_cleanup_ir.substr(
        dynamic_for_guard_function,
        dynamic_for_guard_main - dynamic_for_guard_function
    );
    auto dynamic_for_guard_local_cleanup = dynamic_for_guard_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %guard_scratch.dynamic_array_cleanup"
    );
    auto dynamic_for_guard_body_failure_cleanup = dynamic_for_guard_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %body_scratch.dynamic_array_cleanup",
        dynamic_for_guard_local_cleanup
    );
    auto dynamic_for_guard_iterable_failure_cleanup = dynamic_for_guard_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup",
        dynamic_for_guard_body_failure_cleanup
    );
    auto dynamic_for_guard_failure_return = dynamic_for_guard_function_ir.find(
        "ret { ptr, i64, i64 }",
        dynamic_for_guard_iterable_failure_cleanup
    );
    auto dynamic_for_guard_body_success_cleanup = dynamic_for_guard_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %body_scratch.dynamic_array_cleanup",
        dynamic_for_guard_failure_return
    );
    auto dynamic_for_guard_continue = dynamic_for_guard_function_ir.find(
        "br label %for.continue.",
        dynamic_for_guard_body_success_cleanup
    );
    auto dynamic_for_guard_iterable_success_cleanup = dynamic_for_guard_function_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup",
        dynamic_for_guard_continue
    );
    auto dynamic_for_guard_success_return = dynamic_for_guard_function_ir.find(
        "ret { ptr, i64, i64 }",
        dynamic_for_guard_iterable_success_cleanup
    );
    assert(dynamic_for_guard_local_cleanup != std::string::npos);
    assert(dynamic_for_guard_body_failure_cleanup != std::string::npos);
    assert(dynamic_for_guard_iterable_failure_cleanup != std::string::npos);
    assert(dynamic_for_guard_failure_return != std::string::npos);
    assert(dynamic_for_guard_body_success_cleanup != std::string::npos);
    assert(dynamic_for_guard_continue != std::string::npos);
    assert(dynamic_for_guard_iterable_success_cleanup != std::string::npos);
    assert(dynamic_for_guard_success_return != std::string::npos);
    assert(dynamic_for_guard_local_cleanup < dynamic_for_guard_body_failure_cleanup);
    assert(dynamic_for_guard_body_failure_cleanup < dynamic_for_guard_iterable_failure_cleanup);
    assert(dynamic_for_guard_iterable_failure_cleanup < dynamic_for_guard_failure_return);
    assert(dynamic_for_guard_body_success_cleanup < dynamic_for_guard_continue);
    assert(dynamic_for_guard_iterable_success_cleanup < dynamic_for_guard_success_return);
    assert(
        dynamic_for_guard_function_ir.find("ptr %result.dynamic_array_cleanup") ==
        std::string::npos
    );
    auto dynamic_for_guard_main_ir = dynamic_for_guard_cleanup_ir.substr(dynamic_for_guard_main);
    assert(
        dynamic_for_guard_main_ir.find("ptr %failed.dynamic_array_cleanup") !=
        std::string::npos
    );
    assert(
        dynamic_for_guard_main_ir.find("ptr %succeeded.dynamic_array_cleanup") !=
        std::string::npos
    );

    auto unsafe_early_return_path = fixtures / "unsafe_early_return_run.or";
    assert_cli_run_fixture_success(executable, unsafe_early_return_path);
    auto unsafe_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_early_return_path.string()
    );
    assert(unsafe_early_return_ir.find("define i32 @select") != std::string::npos);
    assert(unsafe_early_return_ir.find("if.then.") != std::string::npos);
    assert(unsafe_early_return_ir.find("ret i32 %tmp") != std::string::npos);

    auto unsafe_final_return_path = fixtures / "unsafe_final_return_run.or";
    assert_cli_run_fixture_success(executable, unsafe_final_return_path);
    auto unsafe_final_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_return_path.string()
    );
    auto unsafe_final_direct = unsafe_final_return_ir.find("define i32 @direct");
    auto unsafe_final_choose = unsafe_final_return_ir.find(
        "define i32 @choose",
        unsafe_final_direct
    );
    auto unsafe_final_classify = unsafe_final_return_ir.find(
        "define i32 @classify",
        unsafe_final_choose
    );
    auto unsafe_final_main = unsafe_final_return_ir.find(
        "define i32 @main",
        unsafe_final_classify
    );
    assert(unsafe_final_direct != std::string::npos);
    assert(unsafe_final_choose != std::string::npos);
    assert(unsafe_final_classify != std::string::npos);
    assert(unsafe_final_main != std::string::npos);
    auto unsafe_final_direct_ir = unsafe_final_return_ir.substr(
        unsafe_final_direct,
        unsafe_final_choose - unsafe_final_direct
    );
    auto unsafe_final_choose_ir = unsafe_final_return_ir.substr(
        unsafe_final_choose,
        unsafe_final_classify - unsafe_final_choose
    );
    auto unsafe_final_classify_ir = unsafe_final_return_ir.substr(
        unsafe_final_classify,
        unsafe_final_main - unsafe_final_classify
    );
    assert(unsafe_final_direct_ir.find("ret i32 10") != std::string::npos);
    assert(unsafe_final_choose_ir.find("ret i32 21") != std::string::npos);
    assert(unsafe_final_choose_ir.find("ret i32 22") != std::string::npos);
    assert(unsafe_final_classify_ir.find("ret i32 31") != std::string::npos);
    assert(unsafe_final_classify_ir.find("ret i32 32") != std::string::npos);

    auto unsafe_final_value_path = fixtures / "unsafe_final_value_run.or";
    assert_cli_run_fixture_success(executable, unsafe_final_value_path);
    auto unsafe_final_value_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_value_path.string()
    );
    assert(unsafe_final_value_ir.find("define i32 @direct") != std::string::npos);
    assert(unsafe_final_value_ir.find("define i32 @rebound") != std::string::npos);
    assert(unsafe_final_value_ir.find("define i32 @choose") != std::string::npos);
    assert(unsafe_final_value_ir.find("define i32 @classify") != std::string::npos);
    assert(unsafe_final_value_ir.find("ret i32 10") != std::string::npos);
    assert(unsafe_final_value_ir.find("%value = add i32 0, 11") != std::string::npos);
    assert(unsafe_final_value_ir.find("ret i32 %value") != std::string::npos);
    assert(unsafe_final_value_ir.find("phi i32 [21") != std::string::npos);
    assert(unsafe_final_value_ir.find("phi i32 [31") != std::string::npos);
    auto unsafe_final_make_values = unsafe_final_value_ir.find("define { ptr, i64, i64 } @make_values");
    auto unsafe_final_value_main = unsafe_final_value_ir.find("define i32 @main", unsafe_final_make_values);
    assert(unsafe_final_make_values != std::string::npos);
    assert(unsafe_final_value_main != std::string::npos);
    auto unsafe_final_make_values_ir = unsafe_final_value_ir.substr(
        unsafe_final_make_values,
        unsafe_final_value_main - unsafe_final_make_values
    );
    auto unsafe_final_value_main_ir = unsafe_final_value_ir.substr(unsafe_final_value_main);
    assert(unsafe_final_make_values_ir.find("@__orison_dynamic_array_deallocate") == std::string::npos);
    assert(unsafe_final_value_main_ir.find("@__orison_dynamic_array_deallocate") != std::string::npos);

    auto unsafe_final_mixed_path = fixtures / "unsafe_final_mixed_return_value_run.or";
    auto unsafe_final_mixed_output = read_command_output(
        executable.string() + " run " + unsafe_final_mixed_path.string()
    );
    assert(
        unsafe_final_mixed_output ==
        "mixed unsafe if cleanup\nmixed unsafe switch cleanup\n"
    );
    auto unsafe_final_mixed_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_mixed_path.string()
    );
    auto unsafe_final_mixed_choose = unsafe_final_mixed_ir.find("define i32 @choose");
    auto unsafe_final_mixed_classify = unsafe_final_mixed_ir.find(
        "define i32 @classify",
        unsafe_final_mixed_choose
    );
    auto unsafe_final_mixed_make_values = unsafe_final_mixed_ir.find(
        "define { ptr, i64, i64 } @make_values",
        unsafe_final_mixed_classify
    );
    auto unsafe_final_mixed_select_values = unsafe_final_mixed_ir.find(
        "define { ptr, i64, i64 } @select_values",
        unsafe_final_mixed_make_values
    );
    auto unsafe_final_mixed_main = unsafe_final_mixed_ir.find(
        "define i32 @main",
        unsafe_final_mixed_select_values
    );
    assert(unsafe_final_mixed_choose != std::string::npos);
    assert(unsafe_final_mixed_classify != std::string::npos);
    assert(unsafe_final_mixed_make_values != std::string::npos);
    assert(unsafe_final_mixed_select_values != std::string::npos);
    assert(unsafe_final_mixed_main != std::string::npos);
    auto unsafe_final_mixed_choose_ir = unsafe_final_mixed_ir.substr(
        unsafe_final_mixed_choose,
        unsafe_final_mixed_classify - unsafe_final_mixed_choose
    );
    auto unsafe_final_mixed_classify_ir = unsafe_final_mixed_ir.substr(
        unsafe_final_mixed_classify,
        unsafe_final_mixed_make_values - unsafe_final_mixed_classify
    );
    auto unsafe_final_mixed_select_values_ir = unsafe_final_mixed_ir.substr(
        unsafe_final_mixed_select_values,
        unsafe_final_mixed_main - unsafe_final_mixed_select_values
    );
    auto unsafe_final_mixed_main_ir = unsafe_final_mixed_ir.substr(unsafe_final_mixed_main);
    assert(unsafe_final_mixed_choose_ir.find("phi i32 [21") != std::string::npos);
    assert(unsafe_final_mixed_classify_ir.find("phi i32 [31") != std::string::npos);
    assert(
        unsafe_final_mixed_choose_ir.find("call i32 (ptr, ...) @printf") <
        unsafe_final_mixed_choose_ir.find("phi i32 [21")
    );
    assert(
        unsafe_final_mixed_classify_ir.find("call i32 (ptr, ...) @printf") <
        unsafe_final_mixed_classify_ir.find("phi i32 [31")
    );
    assert(unsafe_final_mixed_select_values_ir.find("phi { ptr, i64, i64 }") != std::string::npos);
    assert(
        unsafe_final_mixed_select_values_ir.find("@__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(unsafe_final_mixed_main_ir.find("@__orison_dynamic_array_deallocate") != std::string::npos);

    auto unsafe_final_nested_mixed_path = fixtures / "unsafe_final_nested_mixed_return_value_run.or";
    auto unsafe_final_nested_mixed_output = read_command_output(
        executable.string() + " run " + unsafe_final_nested_mixed_path.string()
    );
    assert(unsafe_final_nested_mixed_output == "nested mixed unsafe cleanup\n");
    auto unsafe_final_nested_mixed_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_nested_mixed_path.string()
    );
    auto unsafe_final_nested_scalar = unsafe_final_nested_mixed_ir.find("define i32 @select_scalar");
    auto unsafe_final_nested_make_values = unsafe_final_nested_mixed_ir.find(
        "define { ptr, i64, i64 } @make_values",
        unsafe_final_nested_scalar
    );
    auto unsafe_final_nested_values = unsafe_final_nested_mixed_ir.find(
        "define { ptr, i64, i64 } @select_values",
        unsafe_final_nested_make_values
    );
    auto unsafe_final_nested_main = unsafe_final_nested_mixed_ir.find(
        "define i32 @main",
        unsafe_final_nested_values
    );
    assert(unsafe_final_nested_scalar != std::string::npos);
    assert(unsafe_final_nested_make_values != std::string::npos);
    assert(unsafe_final_nested_values != std::string::npos);
    assert(unsafe_final_nested_main != std::string::npos);
    auto unsafe_final_nested_scalar_ir = unsafe_final_nested_mixed_ir.substr(
        unsafe_final_nested_scalar,
        unsafe_final_nested_make_values - unsafe_final_nested_scalar
    );
    auto unsafe_final_nested_values_ir = unsafe_final_nested_mixed_ir.substr(
        unsafe_final_nested_values,
        unsafe_final_nested_main - unsafe_final_nested_values
    );
    auto unsafe_final_nested_main_ir = unsafe_final_nested_mixed_ir.substr(unsafe_final_nested_main);
    assert(occurrence_count(unsafe_final_nested_scalar_ir, "phi i32") == 3);
    assert(
        unsafe_final_nested_scalar_ir.find("call i32 (ptr, ...) @printf") <
        unsafe_final_nested_scalar_ir.find("phi i32")
    );
    assert(occurrence_count(unsafe_final_nested_values_ir, "phi { ptr, i64, i64 }") == 3);
    assert(
        occurrence_count(
            unsafe_final_nested_values_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    assert(
        occurrence_count(
            unsafe_final_nested_main_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 8
    );

    auto unsafe_final_mixed_choice_path = fixtures / "unsafe_final_mixed_choice_payload_run.or";
    assert_cli_run_fixture_success(executable, unsafe_final_mixed_choice_path);
    auto unsafe_final_mixed_choice_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_mixed_choice_path.string()
    );
    auto unsafe_final_choice_select_ready = unsafe_final_mixed_choice_ir.find(
        "define void @select_ready(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return"
    );
    auto unsafe_final_choice_select_optional = unsafe_final_mixed_choice_ir.find(
        "define void @select_optional(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return",
        unsafe_final_choice_select_ready
    );
    auto unsafe_final_choice_consume = unsafe_final_mixed_choice_ir.find(
        "define i32 @consume",
        unsafe_final_choice_select_optional
    );
    auto unsafe_final_choice_main = unsafe_final_mixed_choice_ir.find(
        "define i32 @main",
        unsafe_final_choice_consume
    );
    assert(unsafe_final_choice_select_ready != std::string::npos);
    assert(unsafe_final_choice_select_optional != std::string::npos);
    assert(unsafe_final_choice_consume != std::string::npos);
    assert(unsafe_final_choice_main != std::string::npos);
    auto unsafe_final_choice_select_ready_ir = unsafe_final_mixed_choice_ir.substr(
        unsafe_final_choice_select_ready,
        unsafe_final_choice_select_optional - unsafe_final_choice_select_ready
    );
    auto unsafe_final_choice_select_optional_ir = unsafe_final_mixed_choice_ir.substr(
        unsafe_final_choice_select_optional,
        unsafe_final_choice_consume - unsafe_final_choice_select_optional
    );
    auto unsafe_final_choice_consume_ir = unsafe_final_mixed_choice_ir.substr(
        unsafe_final_choice_consume,
        unsafe_final_choice_main - unsafe_final_choice_consume
    );
    assert(
        occurrence_count(
            unsafe_final_choice_select_ready_ir,
            "phi { i32, { ptr, i64, i64 } }"
        ) == 1
    );
    assert(
        occurrence_count(
            unsafe_final_choice_select_optional_ir,
            "phi { i32, { ptr, i64, i64 } }"
        ) == 1
    );
    assert(
        unsafe_final_choice_select_ready_ir.find("@__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(
        unsafe_final_choice_select_optional_ir.find("@__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(unsafe_final_choice_consume_ir.find("switch i32") != std::string::npos);
    assert(
        occurrence_count(
            unsafe_final_choice_consume_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );

    auto unsafe_final_mixed_record_path = fixtures / "unsafe_final_mixed_record_field_run.or";
    assert_cli_run_fixture_success(executable, unsafe_final_mixed_record_path);
    auto unsafe_final_mixed_record_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_mixed_record_path.string()
    );
    auto unsafe_final_record_select = unsafe_final_mixed_record_ir.find(
        "define %record.BufferBox @select_box"
    );
    auto unsafe_final_record_main = unsafe_final_mixed_record_ir.find(
        "define i32 @main",
        unsafe_final_record_select
    );
    assert(
        unsafe_final_mixed_record_ir.find(
            "define void @__orison_owned_cleanup.BufferBox(ptr %value)"
        ) != std::string::npos
    );
    assert(unsafe_final_record_select != std::string::npos);
    assert(unsafe_final_record_main != std::string::npos);
    auto unsafe_final_record_select_ir = unsafe_final_mixed_record_ir.substr(
        unsafe_final_record_select,
        unsafe_final_record_main - unsafe_final_record_select
    );
    auto unsafe_final_record_main_ir = unsafe_final_mixed_record_ir.substr(unsafe_final_record_main);
    assert(occurrence_count(unsafe_final_record_select_ir, "phi %record.BufferBox") == 1);
    assert(
        occurrence_count(
            unsafe_final_record_select_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );
    assert(
        unsafe_final_record_select_ir.find("call void @__orison_owned_cleanup.BufferBox") ==
        std::string::npos
    );
    assert(
        occurrence_count(
            unsafe_final_record_main_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 4
    );

    auto unsafe_final_mixed_fixed_array_path =
        fixtures / "unsafe_final_mixed_fixed_array_record_run.or";
    assert_cli_run_fixture_success(executable, unsafe_final_mixed_fixed_array_path);
    auto unsafe_final_mixed_fixed_array_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_final_mixed_fixed_array_path.string()
    );
    auto unsafe_final_fixed_array_select = unsafe_final_mixed_fixed_array_ir.find(
        "define [2 x %record.BufferBox] @select_boxes"
    );
    auto unsafe_final_fixed_array_main = unsafe_final_mixed_fixed_array_ir.find(
        "define i32 @main",
        unsafe_final_fixed_array_select
    );
    assert(unsafe_final_fixed_array_select != std::string::npos);
    assert(unsafe_final_fixed_array_main != std::string::npos);
    auto unsafe_final_fixed_array_select_ir = unsafe_final_mixed_fixed_array_ir.substr(
        unsafe_final_fixed_array_select,
        unsafe_final_fixed_array_main - unsafe_final_fixed_array_select
    );
    auto unsafe_final_fixed_array_main_ir = unsafe_final_mixed_fixed_array_ir.substr(
        unsafe_final_fixed_array_main
    );
    assert(
        occurrence_count(
            unsafe_final_fixed_array_select_ir,
            "phi [2 x %record.BufferBox]"
        ) == 1
    );
    assert(
        occurrence_count(
            unsafe_final_fixed_array_select_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    assert(
        occurrence_count(
            unsafe_final_fixed_array_main_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 8
    );

    auto unsafe_defer_early_return_path = fixtures / "unsafe_defer_early_return_run.or";
    auto unsafe_defer_early_return_output = read_command_output(
        executable.string() + " run " + unsafe_defer_early_return_path.string()
    );
    assert(unsafe_defer_early_return_output == "unsafe defer return\n");
    auto unsafe_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_defer_early_return_path.string()
    );
    auto unsafe_defer_function = unsafe_defer_early_return_ir.find("define i32 @select");
    auto unsafe_defer_call = unsafe_defer_early_return_ir.find("call i32 (ptr, ...) @printf", unsafe_defer_function);
    auto unsafe_defer_return = unsafe_defer_early_return_ir.find("ret i32 7", unsafe_defer_call);
    assert(unsafe_defer_function != std::string::npos);
    assert(unsafe_defer_call != std::string::npos);
    assert(unsafe_defer_return != std::string::npos);
    assert(unsafe_defer_call < unsafe_defer_return);

    auto while_defer_early_return_path = fixtures / "while_defer_early_return_run.or";
    auto while_defer_early_return_output = read_command_output(
        executable.string() + " run " + while_defer_early_return_path.string()
    );
    assert(
        while_defer_early_return_output ==
        "while defer return\nwhile defer return\nwhile defer return\nwhile defer return\n"
    );
    auto while_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + while_defer_early_return_path.string()
    );
    auto while_defer_function = while_defer_early_return_ir.find("define i32 @find_or_count");
    auto while_defer_return_call =
        while_defer_early_return_ir.find("call i32 (ptr, ...) @printf", while_defer_function);
    auto while_defer_return = while_defer_early_return_ir.find("ret i32 %tmp", while_defer_return_call);
    auto while_defer_backedge_call =
        while_defer_early_return_ir.find("call i32 (ptr, ...) @printf", while_defer_return + 1);
    auto while_defer_backedge =
        while_defer_early_return_ir.find("br label %while.condition.", while_defer_backedge_call);
    assert(while_defer_function != std::string::npos);
    assert(while_defer_return_call != std::string::npos);
    assert(while_defer_return != std::string::npos);
    assert(while_defer_backedge_call != std::string::npos);
    assert(while_defer_backedge != std::string::npos);
    assert(while_defer_return_call < while_defer_return);
    assert(while_defer_backedge_call < while_defer_backedge);

    auto repeat_defer_early_return_path = fixtures / "repeat_defer_early_return_run.or";
    auto repeat_defer_early_return_output = read_command_output(
        executable.string() + " run " + repeat_defer_early_return_path.string()
    );
    assert(
        repeat_defer_early_return_output ==
        "repeat defer return\nrepeat defer return\nrepeat defer return\nrepeat defer return\n"
    );
    auto repeat_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_defer_early_return_path.string()
    );
    auto repeat_defer_function = repeat_defer_early_return_ir.find("define i32 @find_or_count");
    auto repeat_defer_return_call =
        repeat_defer_early_return_ir.find("call i32 (ptr, ...) @printf", repeat_defer_function);
    auto repeat_defer_return = repeat_defer_early_return_ir.find("ret i32 %tmp", repeat_defer_return_call);
    auto repeat_defer_condition_call =
        repeat_defer_early_return_ir.find("call i32 (ptr, ...) @printf", repeat_defer_return + 1);
    auto repeat_defer_condition =
        repeat_defer_early_return_ir.find("br label %repeat.condition.", repeat_defer_condition_call);
    assert(repeat_defer_function != std::string::npos);
    assert(repeat_defer_return_call != std::string::npos);
    assert(repeat_defer_return != std::string::npos);
    assert(repeat_defer_condition_call != std::string::npos);
    assert(repeat_defer_condition != std::string::npos);
    assert(repeat_defer_return_call < repeat_defer_return);
    assert(repeat_defer_condition_call < repeat_defer_condition);

    auto for_defer_early_return_path = fixtures / "for_defer_early_return_run.or";
    auto for_defer_early_return_output = read_command_output(
        executable.string() + " run " + for_defer_early_return_path.string()
    );
    assert(
        for_defer_early_return_output ==
        "for defer return\nfor defer return\nfor defer return\nfor defer return\nfor defer return\n"
    );
    auto for_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + for_defer_early_return_path.string()
    );
    auto for_defer_function = for_defer_early_return_ir.find("define i32 @find");
    auto for_defer_return_call =
        for_defer_early_return_ir.find("call i32 (ptr, ...) @printf", for_defer_function);
    auto for_defer_return = for_defer_early_return_ir.find("ret i32 %tmp", for_defer_return_call);
    auto for_defer_iteration_call =
        for_defer_early_return_ir.find("call i32 (ptr, ...) @printf", for_defer_return + 1);
    auto for_defer_iteration =
        for_defer_early_return_ir.find("br label %for.iteration.", for_defer_iteration_call);
    assert(for_defer_function != std::string::npos);
    assert(for_defer_return_call != std::string::npos);
    assert(for_defer_return != std::string::npos);
    assert(for_defer_iteration_call != std::string::npos);
    assert(for_defer_iteration != std::string::npos);
    assert(for_defer_return_call < for_defer_return);
    assert(for_defer_iteration_call < for_defer_iteration);

    auto dynamic_for_defer_early_return_path =
        fixtures / "dynamic_array_for_defer_early_return_run.or";
    auto dynamic_for_defer_early_return_output = read_command_output(
        executable.string() + " run " + dynamic_for_defer_early_return_path.string()
    );
    assert(
        dynamic_for_defer_early_return_output ==
        "dynamic for defer return\ndynamic for defer return\ndynamic for defer return\n"
        "dynamic for defer return\ndynamic for defer return\n"
    );
    auto dynamic_for_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + dynamic_for_defer_early_return_path.string()
    );
    auto dynamic_for_defer_function = dynamic_for_defer_early_return_ir.find("define i32 @find");
    auto dynamic_for_defer_return_call = dynamic_for_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        dynamic_for_defer_function
    );
    auto dynamic_for_defer_deallocate = dynamic_for_defer_early_return_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        dynamic_for_defer_return_call
    );
    auto dynamic_for_defer_return =
        dynamic_for_defer_early_return_ir.find("ret i32 %tmp", dynamic_for_defer_deallocate);
    auto dynamic_for_defer_iteration_call = dynamic_for_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        dynamic_for_defer_return + 1
    );
    auto dynamic_for_defer_continue = dynamic_for_defer_early_return_ir.find(
        "br label %for.continue.",
        dynamic_for_defer_iteration_call
    );
    assert(dynamic_for_defer_function != std::string::npos);
    assert(dynamic_for_defer_return_call != std::string::npos);
    assert(dynamic_for_defer_deallocate != std::string::npos);
    assert(dynamic_for_defer_return != std::string::npos);
    assert(dynamic_for_defer_iteration_call != std::string::npos);
    assert(dynamic_for_defer_continue != std::string::npos);
    assert(dynamic_for_defer_return_call < dynamic_for_defer_deallocate);
    assert(dynamic_for_defer_deallocate < dynamic_for_defer_return);
    assert(dynamic_for_defer_iteration_call < dynamic_for_defer_continue);

    auto literal_for_defer_early_return_path =
        fixtures / "array_literal_for_defer_early_return_run.or";
    auto literal_for_defer_early_return_output = read_command_output(
        executable.string() + " run " + literal_for_defer_early_return_path.string()
    );
    assert(
        literal_for_defer_early_return_output ==
        "literal for defer return\nliteral for defer return\nliteral for defer return\n"
        "literal for defer return\nliteral for defer return\n"
    );
    auto literal_for_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + literal_for_defer_early_return_path.string()
    );
    auto literal_for_defer_function = literal_for_defer_early_return_ir.find("define i32 @find");
    auto literal_for_defer_return_call = literal_for_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        literal_for_defer_function
    );
    auto literal_for_defer_return =
        literal_for_defer_early_return_ir.find("ret i32 %tmp", literal_for_defer_return_call);
    auto literal_for_defer_iteration_call = literal_for_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        literal_for_defer_return + 1
    );
    auto literal_for_defer_iteration = literal_for_defer_early_return_ir.find(
        "br label %for.iteration.",
        literal_for_defer_iteration_call
    );
    assert(literal_for_defer_function != std::string::npos);
    assert(literal_for_defer_return_call != std::string::npos);
    assert(literal_for_defer_return != std::string::npos);
    assert(literal_for_defer_iteration_call != std::string::npos);
    assert(literal_for_defer_iteration != std::string::npos);
    assert(literal_for_defer_return_call < literal_for_defer_return);
    assert(literal_for_defer_iteration_call < literal_for_defer_iteration);

    auto if_defer_early_return_path = fixtures / "if_defer_early_return_run.or";
    auto if_defer_early_return_output = read_command_output(
        executable.string() + " run " + if_defer_early_return_path.string()
    );
    assert(if_defer_early_return_output == "if defer return\nif defer return\n");
    auto if_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + if_defer_early_return_path.string()
    );
    auto if_defer_function = if_defer_early_return_ir.find("define i32 @select");
    auto if_defer_return_call =
        if_defer_early_return_ir.find("call i32 (ptr, ...) @printf", if_defer_function);
    auto if_defer_return = if_defer_early_return_ir.find("ret i32 7", if_defer_return_call);
    auto if_defer_fallthrough_call =
        if_defer_early_return_ir.find("call i32 (ptr, ...) @printf", if_defer_return + 1);
    auto if_defer_merge =
        if_defer_early_return_ir.find("br label %if.merge.", if_defer_fallthrough_call);
    assert(if_defer_function != std::string::npos);
    assert(if_defer_return_call != std::string::npos);
    assert(if_defer_return != std::string::npos);
    assert(if_defer_fallthrough_call != std::string::npos);
    assert(if_defer_merge != std::string::npos);
    assert(if_defer_return_call < if_defer_return);
    assert(if_defer_fallthrough_call < if_defer_merge);

    auto switch_defer_early_return_path = fixtures / "switch_defer_early_return_run.or";
    auto switch_defer_early_return_output = read_command_output(
        executable.string() + " run " + switch_defer_early_return_path.string()
    );
    assert(switch_defer_early_return_output == "switch defer return\nswitch defer return\n");
    auto switch_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + switch_defer_early_return_path.string()
    );
    auto switch_defer_function = switch_defer_early_return_ir.find("define i32 @select");
    auto switch_defer_return_call = switch_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        switch_defer_function
    );
    auto switch_defer_return =
        switch_defer_early_return_ir.find("ret i32 7", switch_defer_return_call);
    auto switch_defer_fallthrough_call = switch_defer_early_return_ir.find(
        "call i32 (ptr, ...) @printf",
        switch_defer_return + 1
    );
    auto switch_defer_merge = switch_defer_early_return_ir.find(
        "br label %switch.merge.",
        switch_defer_fallthrough_call
    );
    assert(switch_defer_function != std::string::npos);
    assert(switch_defer_return_call != std::string::npos);
    assert(switch_defer_return != std::string::npos);
    assert(switch_defer_fallthrough_call != std::string::npos);
    assert(switch_defer_merge != std::string::npos);
    assert(switch_defer_return_call < switch_defer_return);
    assert(switch_defer_fallthrough_call < switch_defer_merge);

    auto guard_defer_early_return_path = fixtures / "guard_defer_early_return_run.or";
    auto guard_defer_early_return_output = read_command_output(
        executable.string() + " run " + guard_defer_early_return_path.string()
    );
    assert(guard_defer_early_return_output == "guard defer return\n");
    auto guard_defer_early_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + guard_defer_early_return_path.string()
    );
    auto guard_defer_function = guard_defer_early_return_ir.find("define i32 @select");
    auto guard_defer_failure =
        guard_defer_early_return_ir.find("guard.failure.", guard_defer_function);
    auto guard_defer_call =
        guard_defer_early_return_ir.find("call i32 (ptr, ...) @printf", guard_defer_failure);
    auto guard_defer_return = guard_defer_early_return_ir.find("ret i32 7", guard_defer_call);
    auto guard_success_merge =
        guard_defer_early_return_ir.find("label %guard.merge.", guard_defer_function);
    assert(guard_defer_function != std::string::npos);
    assert(guard_defer_failure != std::string::npos);
    assert(guard_defer_call != std::string::npos);
    assert(guard_defer_return != std::string::npos);
    assert(guard_success_merge != std::string::npos);
    assert(guard_defer_call < guard_defer_return);

    auto loop_guard_unsafe_return_path =
        fixtures / "loop_guard_unsafe_early_return_run.or";
    assert_cli_run_fixture_success(executable, loop_guard_unsafe_return_path);
    auto loop_guard_unsafe_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + loop_guard_unsafe_return_path.string()
    );
    auto loop_unsafe_function =
        loop_guard_unsafe_return_ir.find("define i32 @select_from_loop");
    auto guard_unsafe_function =
        loop_guard_unsafe_return_ir.find("define i32 @select_from_guard", loop_unsafe_function);
    auto loop_unsafe_condition =
        loop_guard_unsafe_return_ir.find("while.condition.", loop_unsafe_function);
    auto loop_unsafe_early_return =
        loop_guard_unsafe_return_ir.find("ret i32 7", loop_unsafe_condition);
    auto loop_unsafe_exit =
        loop_guard_unsafe_return_ir.find("while.exit.", loop_unsafe_early_return);
    auto loop_unsafe_exhausted_return =
        loop_guard_unsafe_return_ir.find("ret i32 9", loop_unsafe_exit);
    auto guard_unsafe_failure =
        loop_guard_unsafe_return_ir.find("guard.failure.", guard_unsafe_function);
    auto guard_unsafe_early_return =
        loop_guard_unsafe_return_ir.find("ret i32 11", guard_unsafe_failure);
    auto guard_unsafe_merge =
        loop_guard_unsafe_return_ir.find("guard.merge.", guard_unsafe_early_return);
    auto guard_unsafe_success_return =
        loop_guard_unsafe_return_ir.find("ret i32 3", guard_unsafe_merge);
    assert(loop_unsafe_function != std::string::npos);
    assert(guard_unsafe_function != std::string::npos);
    assert(loop_unsafe_condition != std::string::npos);
    assert(loop_unsafe_early_return != std::string::npos);
    assert(loop_unsafe_exit != std::string::npos);
    assert(loop_unsafe_exhausted_return != std::string::npos);
    assert(guard_unsafe_failure != std::string::npos);
    assert(guard_unsafe_early_return != std::string::npos);
    assert(guard_unsafe_merge != std::string::npos);
    assert(guard_unsafe_success_return != std::string::npos);
    assert(loop_unsafe_early_return < loop_unsafe_exit);
    assert(guard_unsafe_early_return < guard_unsafe_merge);

    auto while_if_defer_continue_path = fixtures / "while_if_defer_continue_run.or";
    auto while_if_defer_continue_output = read_command_output(
        executable.string() + " run " + while_if_defer_continue_path.string()
    );
    assert(while_if_defer_continue_output == "continue defer cleanup\n");
    auto while_if_defer_continue_ir = read_command_output(
        executable.string() + " --emit-llvm " + while_if_defer_continue_path.string()
    );
    auto while_if_defer_continue_function =
        while_if_defer_continue_ir.find("define i32 @sum_without_two");
    auto while_if_defer_continue_call = while_if_defer_continue_ir.find(
        "call i32 (ptr, ...) @printf",
        while_if_defer_continue_function
    );
    auto while_if_defer_continue_edge = while_if_defer_continue_ir.find(
        "br label %while.condition.",
        while_if_defer_continue_call
    );
    assert(while_if_defer_continue_function != std::string::npos);
    assert(while_if_defer_continue_call != std::string::npos);
    assert(while_if_defer_continue_edge != std::string::npos);
    assert(while_if_defer_continue_call < while_if_defer_continue_edge);

    auto while_switch_defer_break_path = fixtures / "while_switch_defer_break_run.or";
    auto while_switch_defer_break_output = read_command_output(
        executable.string() + " run " + while_switch_defer_break_path.string()
    );
    assert(while_switch_defer_break_output == "break defer cleanup\n");
    auto while_switch_defer_break_ir = read_command_output(
        executable.string() + " --emit-llvm " + while_switch_defer_break_path.string()
    );
    auto while_switch_defer_break_function =
        while_switch_defer_break_ir.find("define i32 @sum_before_three");
    auto while_switch_defer_break_call = while_switch_defer_break_ir.find(
        "call i32 (ptr, ...) @printf",
        while_switch_defer_break_function
    );
    auto while_switch_defer_break_edge = while_switch_defer_break_ir.find(
        "br label %while.exit.",
        while_switch_defer_break_call
    );
    assert(while_switch_defer_break_function != std::string::npos);
    assert(while_switch_defer_break_call != std::string::npos);
    assert(while_switch_defer_break_edge != std::string::npos);
    assert(while_switch_defer_break_call < while_switch_defer_break_edge);

    auto repeat_if_defer_continue_path = fixtures / "repeat_if_defer_continue_run.or";
    auto repeat_if_defer_continue_output = read_command_output(
        executable.string() + " run " + repeat_if_defer_continue_path.string()
    );
    assert(repeat_if_defer_continue_output == "repeat continue cleanup\n");
    auto repeat_if_defer_continue_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_if_defer_continue_path.string()
    );
    auto repeat_if_defer_continue_function =
        repeat_if_defer_continue_ir.find("define i32 @count_to_two");
    auto repeat_if_defer_continue_call = repeat_if_defer_continue_ir.find(
        "call i32 (ptr, ...) @printf",
        repeat_if_defer_continue_function
    );
    auto repeat_if_defer_continue_edge = repeat_if_defer_continue_ir.find(
        "br label %repeat.condition.",
        repeat_if_defer_continue_call
    );
    assert(repeat_if_defer_continue_function != std::string::npos);
    assert(repeat_if_defer_continue_call != std::string::npos);
    assert(repeat_if_defer_continue_edge != std::string::npos);
    assert(repeat_if_defer_continue_call < repeat_if_defer_continue_edge);

    auto repeat_if_defer_break_path = fixtures / "repeat_if_defer_break_run.or";
    auto repeat_if_defer_break_output = read_command_output(
        executable.string() + " run " + repeat_if_defer_break_path.string()
    );
    assert(repeat_if_defer_break_output == "repeat break cleanup\n");
    auto repeat_if_defer_break_ir = read_command_output(
        executable.string() + " --emit-llvm " + repeat_if_defer_break_path.string()
    );
    auto repeat_if_defer_break_function =
        repeat_if_defer_break_ir.find("define i32 @stop_after_one");
    auto repeat_if_defer_break_call = repeat_if_defer_break_ir.find(
        "call i32 (ptr, ...) @printf",
        repeat_if_defer_break_function
    );
    auto repeat_if_defer_break_edge = repeat_if_defer_break_ir.find(
        "br label %repeat.exit.",
        repeat_if_defer_break_call
    );
    assert(repeat_if_defer_break_function != std::string::npos);
    assert(repeat_if_defer_break_call != std::string::npos);
    assert(repeat_if_defer_break_edge != std::string::npos);
    assert(repeat_if_defer_break_call < repeat_if_defer_break_edge);

    auto for_defer_continue_path = fixtures / "for_defer_continue_run.or";
    auto for_defer_continue_output = read_command_output(
        executable.string() + " run " + for_defer_continue_path.string()
    );
    assert(
        for_defer_continue_output ==
        "fixed for continue cleanup\ndynamic for continue cleanup\n"
    );
    auto for_defer_continue_ir = read_command_output(
        executable.string() + " --emit-llvm " + for_defer_continue_path.string()
    );
    auto fixed_for_defer_continue_function =
        for_defer_continue_ir.find("define i32 @sum_fixed");
    auto fixed_for_defer_continue_call = for_defer_continue_ir.find(
        "call i32 (ptr, ...) @printf",
        fixed_for_defer_continue_function
    );
    auto fixed_for_defer_continue_edge = for_defer_continue_ir.find(
        "br label %for.iteration.",
        fixed_for_defer_continue_call
    );
    auto dynamic_for_defer_continue_function =
        for_defer_continue_ir.find("define i32 @sum_dynamic");
    auto dynamic_for_defer_continue_call = for_defer_continue_ir.find(
        "call i32 (ptr, ...) @printf",
        dynamic_for_defer_continue_function
    );
    auto dynamic_for_defer_continue_edge = for_defer_continue_ir.find(
        "br label %for.continue.",
        dynamic_for_defer_continue_call
    );
    assert(fixed_for_defer_continue_function != std::string::npos);
    assert(fixed_for_defer_continue_call != std::string::npos);
    assert(fixed_for_defer_continue_edge != std::string::npos);
    assert(dynamic_for_defer_continue_function != std::string::npos);
    assert(dynamic_for_defer_continue_call != std::string::npos);
    assert(dynamic_for_defer_continue_edge != std::string::npos);
    assert(fixed_for_defer_continue_call < fixed_for_defer_continue_edge);
    assert(dynamic_for_defer_continue_call < dynamic_for_defer_continue_edge);

    auto for_defer_break_path = fixtures / "for_defer_break_run.or";
    auto for_defer_break_output = read_command_output(
        executable.string() + " run " + for_defer_break_path.string()
    );
    assert(
        for_defer_break_output ==
        "fixed for break cleanup\ndynamic for break cleanup\n"
    );
    auto for_defer_break_ir = read_command_output(
        executable.string() + " --emit-llvm " + for_defer_break_path.string()
    );
    auto fixed_for_defer_break_function =
        for_defer_break_ir.find("define i32 @sum_fixed");
    auto fixed_for_defer_break_call = for_defer_break_ir.find(
        "call i32 (ptr, ...) @printf",
        fixed_for_defer_break_function
    );
    auto fixed_for_defer_break_edge = for_defer_break_ir.find(
        "br label %for.exit.",
        fixed_for_defer_break_call
    );
    auto dynamic_for_defer_break_function =
        for_defer_break_ir.find("define i32 @sum_dynamic");
    auto dynamic_for_defer_break_call = for_defer_break_ir.find(
        "call i32 (ptr, ...) @printf",
        dynamic_for_defer_break_function
    );
    auto dynamic_for_defer_break_edge = for_defer_break_ir.find(
        "br label %for.exit.",
        dynamic_for_defer_break_call
    );
    assert(fixed_for_defer_break_function != std::string::npos);
    assert(fixed_for_defer_break_call != std::string::npos);
    assert(fixed_for_defer_break_edge != std::string::npos);
    assert(dynamic_for_defer_break_function != std::string::npos);
    assert(dynamic_for_defer_break_call != std::string::npos);
    assert(dynamic_for_defer_break_edge != std::string::npos);
    assert(fixed_for_defer_break_call < fixed_for_defer_break_edge);
    assert(dynamic_for_defer_break_call < dynamic_for_defer_break_edge);

    auto recur_nested_conditional_path =
        fixtures / "recur_nested_fixed_array_conditional_cleanup_run.or";
    assert_cli_run_fixture_success(executable, recur_nested_conditional_path);
    auto recur_nested_conditional_ir = read_command_output(
        executable.string() + " --emit-llvm " + recur_nested_conditional_path.string()
    );
    auto recur_choice_function = recur_nested_conditional_ir.find("define i32 @cycle_choices");
    auto recur_maybe_function = recur_nested_conditional_ir.find(
        "define i32 @cycle_maybes",
        recur_choice_function
    );
    auto recur_helper_function = recur_nested_conditional_ir.find(
        "define { ptr, i64, i64 } @make_values",
        recur_maybe_function
    );
    assert(recur_choice_function != std::string::npos);
    assert(recur_maybe_function != std::string::npos);
    assert(recur_helper_function != std::string::npos);

    auto recur_choice_ir = recur_nested_conditional_ir.substr(
        recur_choice_function,
        recur_maybe_function - recur_choice_function
    );
    auto recur_choice_default = recur_choice_ir.find("\nswitch.default.");
    auto recur_choice_then = recur_choice_ir.find("\nif.then.", recur_choice_default);
    auto recur_choice_else = recur_choice_ir.find("\nif.else.", recur_choice_then);
    auto recur_choice_backedge = recur_choice_ir.find("recur.backedge:", recur_choice_else);
    assert(
        recur_choice_ir.find(
            "%rows.recur.current = phi [2 x [2 x { i32, { ptr, i64, i64 } }]]"
        ) != std::string::npos
    );
    assert(recur_choice_default != std::string::npos);
    assert(recur_choice_then != std::string::npos);
    assert(recur_choice_else != std::string::npos);
    assert(recur_choice_backedge != std::string::npos);
    assert(
        occurrence_count(
            recur_choice_ir.substr(0, recur_choice_default),
            "call void @__orison_owned_cleanup.BufferChoice"
        ) == 4
    );
    auto recur_choice_replacement = recur_choice_ir.substr(
        recur_choice_then,
        recur_choice_else - recur_choice_then
    );
    assert(
        occurrence_count(
            recur_choice_replacement,
            "call void @__orison_owned_cleanup.BufferChoice"
        ) == 2
    );
    assert(
        recur_choice_replacement.find(
            "store [2 x { i32, { ptr, i64, i64 } }] zeroinitializer"
        ) != std::string::npos
    );
    auto recur_choice_forwarding = recur_choice_ir.substr(
        recur_choice_else,
        recur_choice_backedge - recur_choice_else
    );
    assert(
        recur_choice_forwarding.find("call void @__orison_owned_cleanup.BufferChoice") ==
        std::string::npos
    );
    assert(recur_choice_ir.find("call i32 @cycle_choices") == std::string::npos);

    auto recur_maybe_ir = recur_nested_conditional_ir.substr(
        recur_maybe_function,
        recur_helper_function - recur_maybe_function
    );
    auto recur_maybe_default = recur_maybe_ir.find("\nswitch.default.");
    auto recur_maybe_then = recur_maybe_ir.find("\nif.then.", recur_maybe_default);
    auto recur_maybe_else = recur_maybe_ir.find("\nif.else.", recur_maybe_then);
    auto recur_maybe_backedge = recur_maybe_ir.find("recur.backedge:", recur_maybe_else);
    assert(
        recur_maybe_ir.find(
            "%rows.recur.current = phi [2 x [2 x { i1, { ptr, i64, i64 } }]]"
        ) != std::string::npos
    );
    assert(recur_maybe_default != std::string::npos);
    assert(recur_maybe_then != std::string::npos);
    assert(recur_maybe_else != std::string::npos);
    assert(recur_maybe_backedge != std::string::npos);
    assert(occurrence_count(recur_maybe_ir.substr(0, recur_maybe_default), ".is_some") == 8);
    auto recur_maybe_replacement = recur_maybe_ir.substr(
        recur_maybe_then,
        recur_maybe_else - recur_maybe_then
    );
    assert(occurrence_count(recur_maybe_replacement, ".is_some") == 4);
    assert(
        recur_maybe_replacement.find(
            "store [2 x { i1, { ptr, i64, i64 } }] zeroinitializer"
        ) != std::string::npos
    );
    auto recur_maybe_forwarding = recur_maybe_ir.substr(
        recur_maybe_else,
        recur_maybe_backedge - recur_maybe_else
    );
    assert(recur_maybe_forwarding.find(".is_some") == std::string::npos);
    assert(recur_maybe_ir.find("call i32 @cycle_maybes") == std::string::npos);

    auto recur_nested_record_path =
        fixtures / "recur_nested_fixed_array_record_cleanup_run.or";
    assert_cli_run_fixture_success(executable, recur_nested_record_path);
    auto recur_nested_record_ir = read_command_output(
        executable.string() + " --emit-llvm " + recur_nested_record_path.string()
    );
    auto recur_record_cleanup = recur_nested_record_ir.find(
        "define void @__orison_owned_cleanup.BufferBox"
    );
    auto recur_record_function = recur_nested_record_ir.find("define i32 @cycle");
    auto recur_record_main = recur_nested_record_ir.find(
        "define i32 @main",
        recur_record_function
    );
    assert(recur_record_cleanup != std::string::npos);
    assert(recur_record_function != std::string::npos);
    assert(recur_record_main != std::string::npos);
    auto recur_record_cleanup_ir = recur_nested_record_ir.substr(
        recur_record_cleanup,
        recur_record_function - recur_record_cleanup
    );
    assert(
        recur_record_cleanup_ir.find("call void @__orison_dynamic_array_deallocate") !=
        std::string::npos
    );
    auto recur_record_ir = recur_nested_record_ir.substr(
        recur_record_function,
        recur_record_main - recur_record_function
    );
    auto recur_record_default = recur_record_ir.find("\nswitch.default.");
    auto recur_record_then = recur_record_ir.find("\nif.then.", recur_record_default);
    auto recur_record_else = recur_record_ir.find("\nif.else.", recur_record_then);
    auto recur_record_backedge = recur_record_ir.find("recur.backedge:", recur_record_else);
    assert(
        recur_record_ir.find(
            "%rows.recur.current = phi [2 x [2 x %record.BufferBox]]"
        ) != std::string::npos
    );
    assert(recur_record_default != std::string::npos);
    assert(recur_record_then != std::string::npos);
    assert(recur_record_else != std::string::npos);
    assert(recur_record_backedge != std::string::npos);
    assert(
        occurrence_count(
            recur_record_ir.substr(0, recur_record_default),
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 4
    );
    auto recur_record_replacement = recur_record_ir.substr(
        recur_record_then,
        recur_record_else - recur_record_then
    );
    assert(
        occurrence_count(
            recur_record_replacement,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 1
    );
    auto recur_record_retained_cleanup = recur_record_replacement.find(
        "call void @__orison_owned_cleanup.BufferBox"
    );
    auto recur_record_transferred_leaf_zero = recur_record_replacement.find(
        "store %record.BufferBox zeroinitializer, ptr "
        "%rows.element0.nested_owned_cleanup.element1",
        recur_record_retained_cleanup
    );
    auto recur_record_transferred_row_zero = recur_record_replacement.find(
        "store [2 x %record.BufferBox] zeroinitializer, ptr "
        "%rows.nested_owned_cleanup.element1",
        recur_record_transferred_leaf_zero
    );
    assert(recur_record_retained_cleanup != std::string::npos);
    assert(recur_record_transferred_leaf_zero != std::string::npos);
    assert(recur_record_transferred_row_zero != std::string::npos);
    assert(recur_record_retained_cleanup < recur_record_transferred_leaf_zero);
    assert(recur_record_transferred_leaf_zero < recur_record_transferred_row_zero);
    auto recur_record_forwarding = recur_record_ir.substr(
        recur_record_else,
        recur_record_backedge - recur_record_else
    );
    assert(
        recur_record_forwarding.find("call void @__orison_owned_cleanup.BufferBox") ==
        std::string::npos
    );
    assert(recur_record_ir.find("call i32 @cycle") == std::string::npos);

    auto recur_nested_record_field_path =
        fixtures / "recur_nested_fixed_array_record_field_transfer_run.or";
    assert_cli_run_fixture_success(executable, recur_nested_record_field_path);
    auto recur_nested_record_field_ir = read_command_output(
        executable.string() + " --emit-llvm " + recur_nested_record_field_path.string()
    );
    auto recur_record_field_cleanup = recur_nested_record_field_ir.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto recur_record_field_function = recur_nested_record_field_ir.find("define i32 @cycle");
    auto recur_record_field_main = recur_nested_record_field_ir.find(
        "define i32 @main",
        recur_record_field_function
    );
    assert(recur_record_field_cleanup != std::string::npos);
    assert(recur_record_field_function != std::string::npos);
    assert(recur_record_field_main != std::string::npos);
    auto recur_record_field_cleanup_ir = recur_nested_record_field_ir.substr(
        recur_record_field_cleanup,
        recur_record_field_function - recur_record_field_cleanup
    );
    assert(
        occurrence_count(
            recur_record_field_cleanup_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    auto recur_record_field_cycle_ir = recur_nested_record_field_ir.substr(
        recur_record_field_function,
        recur_record_field_main - recur_record_field_function
    );
    auto recur_record_field_default = recur_record_field_cycle_ir.find("\nswitch.default.");
    auto recur_record_field_then = recur_record_field_cycle_ir.find(
        "\nif.then.",
        recur_record_field_default
    );
    auto recur_record_field_else = recur_record_field_cycle_ir.find(
        "\nif.else.",
        recur_record_field_then
    );
    auto recur_record_field_backedge = recur_record_field_cycle_ir.find(
        "recur.backedge:",
        recur_record_field_else
    );
    assert(
        recur_record_field_cycle_ir.find(
            "%rows.recur.current = phi [2 x [2 x %record.Holder]]"
        ) != std::string::npos
    );
    assert(recur_record_field_default != std::string::npos);
    assert(recur_record_field_then != std::string::npos);
    assert(recur_record_field_else != std::string::npos);
    assert(recur_record_field_backedge != std::string::npos);
    assert(
        occurrence_count(
            recur_record_field_cycle_ir.substr(0, recur_record_field_default),
            "call void @__orison_owned_cleanup.Holder"
        ) == 4
    );
    auto recur_record_field_replacement = recur_record_field_cycle_ir.substr(
        recur_record_field_then,
        recur_record_field_else - recur_record_field_then
    );
    auto recur_record_field_moved_zero = recur_record_field_replacement.find(
        "%rows.element0.element0.recur.cleanup.left.moved.addr"
    );
    auto recur_record_field_retained_cleanup = recur_record_field_replacement.find(
        "call void @__orison_owned_cleanup.Holder",
        recur_record_field_moved_zero
    );
    auto recur_record_field_transferred_leaf_zero = recur_record_field_replacement.find(
        "store %record.Holder zeroinitializer, ptr "
        "%rows.element0.nested_owned_cleanup.element1",
        recur_record_field_retained_cleanup
    );
    auto recur_record_field_transferred_row_zero = recur_record_field_replacement.find(
        "store [2 x %record.Holder] zeroinitializer, ptr "
        "%rows.nested_owned_cleanup.element1",
        recur_record_field_transferred_leaf_zero
    );
    assert(recur_record_field_moved_zero != std::string::npos);
    assert(recur_record_field_retained_cleanup != std::string::npos);
    assert(recur_record_field_transferred_leaf_zero != std::string::npos);
    assert(recur_record_field_transferred_row_zero != std::string::npos);
    assert(recur_record_field_moved_zero < recur_record_field_retained_cleanup);
    assert(recur_record_field_retained_cleanup < recur_record_field_transferred_leaf_zero);
    assert(recur_record_field_transferred_leaf_zero < recur_record_field_transferred_row_zero);
    auto recur_record_field_forwarding = recur_record_field_cycle_ir.substr(
        recur_record_field_else,
        recur_record_field_backedge - recur_record_field_else
    );
    assert(
        recur_record_field_forwarding.find("call void @__orison_owned_cleanup.Holder") ==
        std::string::npos
    );
    assert(recur_record_field_cycle_ir.find("call i32 @cycle") == std::string::npos);

    auto recur_nested_record_nested_field_path =
        fixtures / "recur_nested_fixed_array_nested_record_field_transfer_run.or";
    assert_cli_run_fixture_success(executable, recur_nested_record_nested_field_path);
    auto recur_nested_record_nested_field_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        recur_nested_record_nested_field_path.string()
    );
    auto recur_nested_inner_cleanup = recur_nested_record_nested_field_ir.find(
        "define void @__orison_owned_cleanup.Inner"
    );
    auto recur_nested_outer_cleanup = recur_nested_record_nested_field_ir.find(
        "define void @__orison_owned_cleanup.Outer",
        recur_nested_inner_cleanup
    );
    auto recur_nested_field_function = recur_nested_record_nested_field_ir.find(
        "define i32 @cycle",
        recur_nested_outer_cleanup
    );
    auto recur_nested_field_main = recur_nested_record_nested_field_ir.find(
        "define i32 @main",
        recur_nested_field_function
    );
    assert(recur_nested_inner_cleanup != std::string::npos);
    assert(recur_nested_outer_cleanup != std::string::npos);
    assert(recur_nested_field_function != std::string::npos);
    assert(recur_nested_field_main != std::string::npos);
    auto recur_nested_inner_cleanup_ir = recur_nested_record_nested_field_ir.substr(
        recur_nested_inner_cleanup,
        recur_nested_outer_cleanup - recur_nested_inner_cleanup
    );
    auto recur_nested_outer_cleanup_ir = recur_nested_record_nested_field_ir.substr(
        recur_nested_outer_cleanup,
        recur_nested_field_function - recur_nested_outer_cleanup
    );
    assert(
        occurrence_count(
            recur_nested_inner_cleanup_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    auto recur_nested_inner_cleanup_call = recur_nested_outer_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Inner"
    );
    auto recur_nested_tail_cleanup = recur_nested_outer_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        recur_nested_inner_cleanup_call
    );
    assert(recur_nested_inner_cleanup_call != std::string::npos);
    assert(recur_nested_tail_cleanup != std::string::npos);
    assert(recur_nested_inner_cleanup_call < recur_nested_tail_cleanup);

    auto recur_nested_field_cycle_ir = recur_nested_record_nested_field_ir.substr(
        recur_nested_field_function,
        recur_nested_field_main - recur_nested_field_function
    );
    auto recur_nested_field_default = recur_nested_field_cycle_ir.find("\nswitch.default.");
    auto recur_nested_field_then = recur_nested_field_cycle_ir.find(
        "\nif.then.",
        recur_nested_field_default
    );
    auto recur_nested_field_else = recur_nested_field_cycle_ir.find(
        "\nif.else.",
        recur_nested_field_then
    );
    auto recur_nested_field_backedge = recur_nested_field_cycle_ir.find(
        "recur.backedge:",
        recur_nested_field_else
    );
    assert(
        recur_nested_field_cycle_ir.find(
            "%rows.recur.current = phi [2 x [2 x %record.Outer]]"
        ) != std::string::npos
    );
    assert(recur_nested_field_default != std::string::npos);
    assert(recur_nested_field_then != std::string::npos);
    assert(recur_nested_field_else != std::string::npos);
    assert(recur_nested_field_backedge != std::string::npos);
    assert(
        occurrence_count(
            recur_nested_field_cycle_ir.substr(0, recur_nested_field_default),
            "call void @__orison_owned_cleanup.Outer"
        ) == 4
    );
    auto recur_nested_field_replacement = recur_nested_field_cycle_ir.substr(
        recur_nested_field_then,
        recur_nested_field_else - recur_nested_field_then
    );
    auto recur_nested_inner_address = recur_nested_field_replacement.find(
        "%rows.element0.element0.recur.cleanup.inner.moved.addr"
    );
    auto recur_nested_first_zero = recur_nested_field_replacement.find(
        "%rows.element0.element0.inner.recur.cleanup.first.moved.addr",
        recur_nested_inner_address
    );
    auto recur_nested_retained_cleanup = recur_nested_field_replacement.find(
        "call void @__orison_owned_cleanup.Outer",
        recur_nested_first_zero
    );
    auto recur_nested_transferred_leaf_zero = recur_nested_field_replacement.find(
        "store %record.Outer zeroinitializer, ptr "
        "%rows.element0.nested_owned_cleanup.element1",
        recur_nested_retained_cleanup
    );
    auto recur_nested_transferred_row_zero = recur_nested_field_replacement.find(
        "store [2 x %record.Outer] zeroinitializer, ptr "
        "%rows.nested_owned_cleanup.element1",
        recur_nested_transferred_leaf_zero
    );
    assert(recur_nested_inner_address != std::string::npos);
    assert(recur_nested_first_zero != std::string::npos);
    assert(recur_nested_retained_cleanup != std::string::npos);
    assert(recur_nested_transferred_leaf_zero != std::string::npos);
    assert(recur_nested_transferred_row_zero != std::string::npos);
    assert(recur_nested_inner_address < recur_nested_first_zero);
    assert(recur_nested_first_zero < recur_nested_retained_cleanup);
    assert(recur_nested_retained_cleanup < recur_nested_transferred_leaf_zero);
    assert(recur_nested_transferred_leaf_zero < recur_nested_transferred_row_zero);
    auto recur_nested_field_forwarding = recur_nested_field_cycle_ir.substr(
        recur_nested_field_else,
        recur_nested_field_backedge - recur_nested_field_else
    );
    assert(
        recur_nested_field_forwarding.find("call void @__orison_owned_cleanup.Outer") ==
        std::string::npos
    );
    assert(recur_nested_field_cycle_ir.find("call i32 @cycle") == std::string::npos);

    auto recur_view_path = fixtures / "recur_view_parameters.or";
    auto recur_view_ir = read_command_output(
        executable.string() + " --emit-llvm " + recur_view_path.string()
    );
    auto recur_view_function = recur_view_ir.find("define i64 @length_after");
    auto recur_view_main = recur_view_ir.find(
        "define i32 @main",
        recur_view_function
    );
    assert(recur_view_function != std::string::npos);
    assert(recur_view_main != std::string::npos);
    auto recur_view_function_ir = recur_view_ir.substr(
        recur_view_function,
        recur_view_main - recur_view_function
    );
    assert(
        recur_view_function_ir.find(
            "%values.recur.current = phi { ptr, i64 }"
        ) != std::string::npos
    );
    assert(
        recur_view_function_ir.find(
            "%remaining.recur.current = phi i32"
        ) != std::string::npos
    );
    assert(recur_view_function_ir.find("recur.backedge:") != std::string::npos);
    assert(
        recur_view_function_ir.find(
            "call { ptr, i64 } @forward_view({ ptr, i64 } %values.recur.current)"
        ) != std::string::npos
    );
    assert(recur_view_function_ir.find("call i64 @length_after") == std::string::npos);
    auto alternating_view_function = recur_view_ir.find(
        "define i64 @alternating_length_after"
    );
    auto plain_view_function = recur_view_ir.find(
        "define i64 @plain_length_after",
        alternating_view_function
    );
    assert(alternating_view_function != std::string::npos);
    assert(plain_view_function != std::string::npos);
    auto alternating_view_function_ir = recur_view_ir.substr(
        alternating_view_function,
        plain_view_function - alternating_view_function
    );
    assert(
        alternating_view_function_ir.find(
            "call { ptr, i64 } @forward_view({ ptr, i64 } %values.recur.current)"
        ) != std::string::npos
    );
    assert(
        alternating_view_function_ir.find(
            "call { ptr, i64 } @alternate_view({ ptr, i64 } %values.recur.current)"
        ) != std::string::npos
    );
    assert(
        alternating_view_function_ir.find(
            "%values.recur.next = phi { ptr, i64 } "
            "[ %tmp1, %if.then.1 ], [ %tmp3, %if.else.1 ]"
        ) != std::string::npos
    );
    assert(
        alternating_view_function_ir.find("call i64 @alternating_length_after") ==
        std::string::npos
    );
    assert(
        recur_view_ir.find(
            "define i64 @plain_length_after({ ptr, i64 } %values, i32 %remaining)"
        ) != std::string::npos
    );
    assert(
        recur_view_ir.find(
            "define i64 @exclusive_length_after({ ptr, i64 } %values, i32 %remaining)"
        ) != std::string::npos
    );
    assert(occurrence_count(recur_view_ir, "%values.recur.current = phi { ptr, i64 }") == 4);
    assert(recur_view_ir.find("call i64 @plain_length_after") == std::string::npos);
    assert(recur_view_ir.find("call i64 @exclusive_length_after") == std::string::npos);

    auto tail_call_choice_return_path = fixtures / "tail_call_choice_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_choice_return_path);
    auto tail_call_choice_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_choice_return_path.string()
    );
    auto tail_choice_forward = tail_call_choice_return_ir.find(
        "define { i32, i32 } @forward"
    );
    auto tail_choice_unpack = tail_call_choice_return_ir.find(
        "define i32 @unpack",
        tail_choice_forward
    );
    assert(tail_choice_forward != std::string::npos);
    assert(tail_choice_unpack != std::string::npos);
    auto tail_choice_forward_ir = tail_call_choice_return_ir.substr(
        tail_choice_forward,
        tail_choice_unpack - tail_choice_forward
    );
    assert(
        tail_choice_forward_ir.find(
            "  %tmp0 = musttail call { i32, i32 } @target(i32 %value)\n"
            "  ret { i32, i32 } %tmp0\n"
        ) != std::string::npos
    );
    assert(occurrence_count(tail_choice_forward_ir, "musttail call") == 1);

    auto tail_call_aggregate_return_path =
        fixtures / "tail_call_aggregate_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_aggregate_return_path);
    auto tail_call_aggregate_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_aggregate_return_path.string()
    );
    auto tail_pair_forward = tail_call_aggregate_return_ir.find(
        "define %record.Pair @forward_pair"
    );
    auto tail_array_target = tail_call_aggregate_return_ir.find(
        "define [2 x i32] @target_array",
        tail_pair_forward
    );
    auto tail_array_forward = tail_call_aggregate_return_ir.find(
        "define [2 x i32] @forward_array",
        tail_array_target
    );
    auto tail_aggregate_main = tail_call_aggregate_return_ir.find(
        "define i32 @main",
        tail_array_forward
    );
    assert(tail_pair_forward != std::string::npos);
    assert(tail_array_target != std::string::npos);
    assert(tail_array_forward != std::string::npos);
    assert(tail_aggregate_main != std::string::npos);
    auto tail_pair_forward_ir = tail_call_aggregate_return_ir.substr(
        tail_pair_forward,
        tail_array_target - tail_pair_forward
    );
    auto tail_array_forward_ir = tail_call_aggregate_return_ir.substr(
        tail_array_forward,
        tail_aggregate_main - tail_array_forward
    );
    assert(
        tail_pair_forward_ir.find(
            "  %tmp0 = musttail call %record.Pair @target_pair(i32 %value)\n"
            "  ret %record.Pair %tmp0\n"
        ) != std::string::npos
    );
    assert(
        tail_array_forward_ir.find(
            "  %tmp0 = musttail call [2 x i32] @target_array(i32 %value)\n"
            "  ret [2 x i32] %tmp0\n"
        ) != std::string::npos
    );

    auto tail_call_dynamic_array_return_path =
        fixtures / "tail_call_dynamic_array_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_dynamic_array_return_path);
    auto tail_call_dynamic_array_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_dynamic_array_return_path.string()
    );
    auto tail_dynamic_array_target = tail_call_dynamic_array_return_ir.find(
        "define { ptr, i64, i64 } @target"
    );
    auto tail_dynamic_array_forward = tail_call_dynamic_array_return_ir.find(
        "define { ptr, i64, i64 } @forward",
        tail_dynamic_array_target
    );
    auto tail_dynamic_array_main = tail_call_dynamic_array_return_ir.find(
        "define i32 @main",
        tail_dynamic_array_forward
    );
    assert(tail_dynamic_array_target != std::string::npos);
    assert(tail_dynamic_array_forward != std::string::npos);
    assert(tail_dynamic_array_main != std::string::npos);
    auto tail_dynamic_array_target_ir = tail_call_dynamic_array_return_ir.substr(
        tail_dynamic_array_target,
        tail_dynamic_array_forward - tail_dynamic_array_target
    );
    auto tail_dynamic_array_forward_ir = tail_call_dynamic_array_return_ir.substr(
        tail_dynamic_array_forward,
        tail_dynamic_array_main - tail_dynamic_array_forward
    );
    auto tail_dynamic_array_main_ir = tail_call_dynamic_array_return_ir.substr(
        tail_dynamic_array_main
    );
    assert(
        tail_dynamic_array_forward_ir.find(
            "  %tmp0 = musttail call { ptr, i64, i64 } @target(i32 %value)\n"
            "  ret { ptr, i64, i64 } %tmp0\n"
        ) != std::string::npos
    );
    assert(
        tail_dynamic_array_target_ir.find("call void @__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(
        tail_dynamic_array_forward_ir.find("call void @__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(
        occurrence_count(
            tail_dynamic_array_main_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );
    auto tail_dynamic_array_read = tail_dynamic_array_main_ir.find(
        ".dynamic_array_index1.value = load i32"
    );
    auto tail_dynamic_array_cleanup = tail_dynamic_array_main_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    assert(tail_dynamic_array_read != std::string::npos);
    assert(tail_dynamic_array_cleanup != std::string::npos);
    assert(tail_dynamic_array_read < tail_dynamic_array_cleanup);

    auto tail_call_owned_dynamic_array_return_path =
        fixtures / "tail_call_owned_dynamic_array_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_dynamic_array_return_path);
    auto tail_call_owned_dynamic_array_return_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        tail_call_owned_dynamic_array_return_path.string()
    );
    auto tail_owned_dynamic_array_target = tail_call_owned_dynamic_array_return_ir.find(
        "define { ptr, i64, i64 } @target"
    );
    auto tail_owned_dynamic_array_forward = tail_call_owned_dynamic_array_return_ir.find(
        "define { ptr, i64, i64 } @forward",
        tail_owned_dynamic_array_target
    );
    auto tail_owned_dynamic_array_main = tail_call_owned_dynamic_array_return_ir.find(
        "define i32 @main",
        tail_owned_dynamic_array_forward
    );
    assert(tail_owned_dynamic_array_target != std::string::npos);
    assert(tail_owned_dynamic_array_forward != std::string::npos);
    assert(tail_owned_dynamic_array_main != std::string::npos);
    auto tail_owned_dynamic_array_target_ir = tail_call_owned_dynamic_array_return_ir.substr(
        tail_owned_dynamic_array_target,
        tail_owned_dynamic_array_forward - tail_owned_dynamic_array_target
    );
    auto tail_owned_dynamic_array_forward_ir = tail_call_owned_dynamic_array_return_ir.substr(
        tail_owned_dynamic_array_forward,
        tail_owned_dynamic_array_main - tail_owned_dynamic_array_forward
    );
    auto tail_owned_dynamic_array_main_ir = tail_call_owned_dynamic_array_return_ir.substr(
        tail_owned_dynamic_array_main
    );
    assert(
        tail_owned_dynamic_array_forward_ir.find(
            "  %tmp0 = musttail call { ptr, i64, i64 } @target(i32 %value)\n"
            "  ret { ptr, i64, i64 } %tmp0\n"
        ) != std::string::npos
    );
    assert(
        tail_owned_dynamic_array_target_ir.find("call void @__orison_owned_cleanup.Payload") ==
        std::string::npos
    );
    assert(
        tail_owned_dynamic_array_forward_ir.find("call void @__orison_owned_cleanup.Payload") ==
        std::string::npos
    );
    assert(
        tail_owned_dynamic_array_target_ir.find("call void @__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    assert(
        tail_owned_dynamic_array_forward_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        occurrence_count(
            tail_owned_dynamic_array_main_ir,
            "call void @__orison_owned_cleanup.Payload"
        ) == 1
    );
    assert(
        occurrence_count(
            tail_owned_dynamic_array_main_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );
    auto tail_owned_dynamic_array_read = tail_owned_dynamic_array_main_ir.find(
        "  %tmp3 = load i32, ptr %tmp2"
    );
    auto tail_owned_dynamic_array_element_cleanup = tail_owned_dynamic_array_main_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto tail_owned_dynamic_array_deallocation = tail_owned_dynamic_array_main_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    assert(tail_owned_dynamic_array_read != std::string::npos);
    assert(tail_owned_dynamic_array_element_cleanup != std::string::npos);
    assert(tail_owned_dynamic_array_deallocation != std::string::npos);
    assert(tail_owned_dynamic_array_read < tail_owned_dynamic_array_element_cleanup);
    assert(tail_owned_dynamic_array_element_cleanup < tail_owned_dynamic_array_deallocation);

    auto tail_call_owned_record_return_path =
        fixtures / "tail_call_owned_record_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_record_return_path);
    auto tail_call_owned_record_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_owned_record_return_path.string()
    );
    auto tail_owned_record_return_cleanup = tail_call_owned_record_return_ir.find(
        "define void @__orison_owned_cleanup.BufferBox"
    );
    auto tail_owned_record_return_target = tail_call_owned_record_return_ir.find(
        "define %record.BufferBox @target",
        tail_owned_record_return_cleanup
    );
    auto tail_owned_record_return_forward = tail_call_owned_record_return_ir.find(
        "define %record.BufferBox @forward",
        tail_owned_record_return_target
    );
    auto tail_owned_record_return_main = tail_call_owned_record_return_ir.find(
        "define i32 @main",
        tail_owned_record_return_forward
    );
    assert(tail_owned_record_return_cleanup != std::string::npos);
    assert(tail_owned_record_return_target != std::string::npos);
    assert(tail_owned_record_return_forward != std::string::npos);
    assert(tail_owned_record_return_main != std::string::npos);
    auto tail_owned_record_return_cleanup_ir = tail_call_owned_record_return_ir.substr(
        tail_owned_record_return_cleanup,
        tail_owned_record_return_target - tail_owned_record_return_cleanup
    );
    auto tail_owned_record_return_target_ir = tail_call_owned_record_return_ir.substr(
        tail_owned_record_return_target,
        tail_owned_record_return_forward - tail_owned_record_return_target
    );
    auto tail_owned_record_return_forward_ir = tail_call_owned_record_return_ir.substr(
        tail_owned_record_return_forward,
        tail_owned_record_return_main - tail_owned_record_return_forward
    );
    auto tail_owned_record_return_main_ir = tail_call_owned_record_return_ir.substr(
        tail_owned_record_return_main
    );
    assert(
        tail_owned_record_return_forward_ir.find(
            "  %tmp0 = musttail call %record.BufferBox @target(i32 %value)\n"
            "  ret %record.BufferBox %tmp0\n"
        ) != std::string::npos
    );
    assert(
        tail_owned_record_return_target_ir.find(
            "call void @__orison_owned_cleanup.BufferBox"
        ) == std::string::npos
    );
    assert(
        tail_owned_record_return_forward_ir.find(
            "call void @__orison_owned_cleanup.BufferBox"
        ) == std::string::npos
    );
    assert(
        tail_owned_record_return_target_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        tail_owned_record_return_forward_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        occurrence_count(
            tail_owned_record_return_main_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 1
    );
    assert(
        tail_owned_record_return_main_ir.find("call void @__orison_owned_cleanup.Payload") ==
        std::string::npos
    );
    assert(
        tail_owned_record_return_main_ir.find("call void @__orison_dynamic_array_deallocate") ==
        std::string::npos
    );
    auto tail_owned_record_return_element_cleanup =
        tail_owned_record_return_cleanup_ir.find("call void @__orison_owned_cleanup.Payload");
    auto tail_owned_record_return_deallocation = tail_owned_record_return_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    assert(tail_owned_record_return_element_cleanup != std::string::npos);
    assert(tail_owned_record_return_deallocation != std::string::npos);
    assert(tail_owned_record_return_element_cleanup < tail_owned_record_return_deallocation);
    auto tail_owned_record_return_read = tail_owned_record_return_main_ir.find(
        "  %tmp5 = load i32, ptr %tmp4"
    );
    auto tail_owned_record_return_caller_cleanup = tail_owned_record_return_main_ir.find(
        "call void @__orison_owned_cleanup.BufferBox"
    );
    assert(tail_owned_record_return_read != std::string::npos);
    assert(tail_owned_record_return_caller_cleanup != std::string::npos);
    assert(tail_owned_record_return_read < tail_owned_record_return_caller_cleanup);

    auto tail_call_owned_choice_return_path =
        fixtures / "tail_call_owned_choice_return_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_choice_return_path);
    auto tail_call_owned_choice_return_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_owned_choice_return_path.string()
    );
    auto tail_owned_choice_return_target_ready = tail_call_owned_choice_return_ir.find(
        "define void @target_ready(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return, "
        "i32 %value)"
    );
    auto tail_owned_choice_return_target_empty = tail_call_owned_choice_return_ir.find(
        "define void @target_empty(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return)",
        tail_owned_choice_return_target_ready
    );
    auto tail_owned_choice_return_forward_ready = tail_call_owned_choice_return_ir.find(
        "define void @forward_ready(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return, "
        "i32 %value)",
        tail_owned_choice_return_target_empty
    );
    auto tail_owned_choice_return_forward_empty = tail_call_owned_choice_return_ir.find(
        "define void @forward_empty(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return)",
        tail_owned_choice_return_forward_ready
    );
    auto tail_owned_choice_return_main = tail_call_owned_choice_return_ir.find(
        "define i32 @main",
        tail_owned_choice_return_forward_empty
    );
    assert(tail_owned_choice_return_target_ready != std::string::npos);
    assert(tail_owned_choice_return_target_empty != std::string::npos);
    assert(tail_owned_choice_return_forward_ready != std::string::npos);
    assert(tail_owned_choice_return_forward_empty != std::string::npos);
    assert(tail_owned_choice_return_main != std::string::npos);
    auto tail_owned_choice_return_target_ready_ir = tail_call_owned_choice_return_ir.substr(
        tail_owned_choice_return_target_ready,
        tail_owned_choice_return_target_empty - tail_owned_choice_return_target_ready
    );
    auto tail_owned_choice_return_target_empty_ir = tail_call_owned_choice_return_ir.substr(
        tail_owned_choice_return_target_empty,
        tail_owned_choice_return_forward_ready - tail_owned_choice_return_target_empty
    );
    auto tail_owned_choice_return_forward_ready_ir = tail_call_owned_choice_return_ir.substr(
        tail_owned_choice_return_forward_ready,
        tail_owned_choice_return_forward_empty - tail_owned_choice_return_forward_ready
    );
    auto tail_owned_choice_return_forward_empty_ir = tail_call_owned_choice_return_ir.substr(
        tail_owned_choice_return_forward_empty,
        tail_owned_choice_return_main - tail_owned_choice_return_forward_empty
    );
    auto tail_owned_choice_return_main_ir = tail_call_owned_choice_return_ir.substr(
        tail_owned_choice_return_main
    );
    assert(
        tail_owned_choice_return_forward_ready_ir.find(
            "  musttail call void @target_ready(ptr sret({ i32, { ptr, i64, i64 } }) "
            "%__orison_return, i32 %value)\n"
            "  ret void\n"
        ) != std::string::npos
    );
    assert(
        tail_owned_choice_return_forward_empty_ir.find(
            "  musttail call void @target_empty(ptr sret({ i32, { ptr, i64, i64 } }) "
            "%__orison_return)\n"
            "  ret void\n"
        ) != std::string::npos
    );
    assert(
        tail_owned_choice_return_target_ready_ir.find(
            "store { i32, { ptr, i64, i64 } } %tmp4, ptr %__orison_return"
        ) != std::string::npos
    );
    assert(
        tail_owned_choice_return_target_empty_ir.find(
            "store { i32, { ptr, i64, i64 } } %tmp0, ptr %__orison_return"
        ) != std::string::npos
    );
    assert(
        tail_owned_choice_return_target_ready_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        tail_owned_choice_return_forward_ready_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        tail_owned_choice_return_forward_empty_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) == std::string::npos
    );
    assert(
        tail_owned_choice_return_main_ir.find(
            "%empty.Ready.values.choice_dynamic_array_cleanup4.is_active = icmp eq i32 "
        ) != std::string::npos
    );
    assert(
        tail_owned_choice_return_main_ir.find(
            "%ready.Ready.values.choice_dynamic_array_cleanup7.is_active = icmp eq i32 "
        ) != std::string::npos
    );
    auto tail_owned_choice_return_ready_cleanup = tail_owned_choice_return_main_ir.find(
        "call void @__orison_owned_cleanup.Payload",
        tail_owned_choice_return_main_ir.find("ready.Ready.values.choice_dynamic_array_cleanup1.drop.body:")
    );
    auto tail_owned_choice_return_ready_deallocation = tail_owned_choice_return_main_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_owned_choice_return_ready_cleanup
    );
    assert(tail_owned_choice_return_ready_cleanup != std::string::npos);
    assert(tail_owned_choice_return_ready_deallocation != std::string::npos);
    assert(tail_owned_choice_return_ready_cleanup < tail_owned_choice_return_ready_deallocation);

    auto tail_call_deferred_cleanup_path = fixtures / "tail_call_deferred_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_deferred_cleanup_path);
    auto tail_call_deferred_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_deferred_cleanup_path.string()
    );
    auto tail_forward_function = tail_call_deferred_cleanup_ir.find("define i32 @forward");
    auto tail_guard_function = tail_call_deferred_cleanup_ir.find(
        "define i32 @guard_forward",
        tail_forward_function
    );
    auto tail_main_function = tail_call_deferred_cleanup_ir.find(
        "define i32 @main",
        tail_guard_function
    );
    assert(tail_forward_function != std::string::npos);
    assert(tail_guard_function != std::string::npos);
    assert(tail_main_function != std::string::npos);

    auto tail_forward_ir = tail_call_deferred_cleanup_ir.substr(
        tail_forward_function,
        tail_guard_function - tail_forward_function
    );
    auto tail_forward_argument = tail_forward_ir.find("add i32 %value, 1");
    auto tail_forward_cleanup = tail_forward_ir.find("call void @cleanup(i32 %value)");
    auto tail_forward_call = tail_forward_ir.find("musttail call i32 @target(i32 ");
    auto tail_forward_return = tail_forward_ir.find("ret i32 ", tail_forward_call);
    assert(tail_forward_argument != std::string::npos);
    assert(tail_forward_cleanup != std::string::npos);
    assert(tail_forward_call != std::string::npos);
    assert(tail_forward_return != std::string::npos);
    assert(tail_forward_argument < tail_forward_cleanup);
    assert(tail_forward_cleanup < tail_forward_call);
    assert(tail_forward_call < tail_forward_return);

    auto tail_guard_ir = tail_call_deferred_cleanup_ir.substr(
        tail_guard_function,
        tail_main_function - tail_guard_function
    );
    auto tail_guard_argument = tail_guard_ir.find("add i32 %value, 2");
    auto tail_guard_cleanup = tail_guard_ir.find("call void @cleanup(i32 %value)");
    auto tail_guard_failure_call = tail_guard_ir.find(
        "musttail call i32 @target(i32 ",
        tail_guard_cleanup
    );
    auto tail_guard_failure_return = tail_guard_ir.find("ret i32 ", tail_guard_failure_call);
    assert(tail_guard_argument != std::string::npos);
    assert(tail_guard_cleanup != std::string::npos);
    assert(tail_guard_failure_call != std::string::npos);
    assert(tail_guard_failure_return != std::string::npos);
    assert(tail_guard_argument < tail_guard_cleanup);
    assert(tail_guard_cleanup < tail_guard_failure_call);
    assert(tail_guard_failure_call < tail_guard_failure_return);
    assert(occurrence_count(tail_guard_ir, "call void @cleanup(i32 %value)") == 1);
    assert(occurrence_count(tail_guard_ir, "musttail call i32 @target(i32 ") == 2);

    auto tail_call_owned_record_cleanup_path =
        fixtures / "tail_call_owned_record_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_record_cleanup_path);
    auto tail_call_owned_record_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_owned_record_cleanup_path.string()
    );
    auto tail_owned_record_forward = tail_call_owned_record_cleanup_ir.find(
        "define i32 @forward"
    );
    auto tail_owned_record_main = tail_call_owned_record_cleanup_ir.find(
        "define i32 @main",
        tail_owned_record_forward
    );
    assert(tail_owned_record_forward != std::string::npos);
    assert(tail_owned_record_main != std::string::npos);
    auto tail_owned_record_forward_ir = tail_call_owned_record_cleanup_ir.substr(
        tail_owned_record_forward,
        tail_owned_record_main - tail_owned_record_forward
    );
    auto tail_owned_record_argument = tail_owned_record_forward_ir.find("add i32 ");
    auto tail_owned_record_cleanup = tail_owned_record_forward_ir.find(
        "call void @__orison_owned_cleanup.BufferBox"
    );
    auto tail_owned_record_call = tail_owned_record_forward_ir.find(
        "musttail call i32 @target(i32 "
    );
    auto tail_owned_record_return = tail_owned_record_forward_ir.find(
        "ret i32 ",
        tail_owned_record_call
    );
    assert(tail_owned_record_argument != std::string::npos);
    assert(tail_owned_record_cleanup != std::string::npos);
    assert(tail_owned_record_call != std::string::npos);
    assert(tail_owned_record_return != std::string::npos);
    assert(tail_owned_record_argument < tail_owned_record_cleanup);
    assert(tail_owned_record_cleanup < tail_owned_record_call);
    assert(tail_owned_record_call < tail_owned_record_return);
    assert(
        occurrence_count(
            tail_owned_record_forward_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 1
    );

    auto tail_call_owned_choice_cleanup_path =
        fixtures / "tail_call_owned_choice_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_choice_cleanup_path);
    auto tail_call_owned_choice_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_owned_choice_cleanup_path.string()
    );
    assert(
        tail_call_owned_choice_cleanup_ir.find(
            "%BufferChoice.drop.Ready.is_active = icmp eq i32 %BufferChoice.drop.tag, 0"
        ) != std::string::npos
    );
    auto tail_owned_choice_ready = tail_call_owned_choice_cleanup_ir.find(
        "define i32 @forward_ready"
    );
    auto tail_owned_choice_empty = tail_call_owned_choice_cleanup_ir.find(
        "define i32 @forward_empty",
        tail_owned_choice_ready
    );
    auto tail_owned_choice_main = tail_call_owned_choice_cleanup_ir.find(
        "define i32 @main",
        tail_owned_choice_empty
    );
    assert(tail_owned_choice_ready != std::string::npos);
    assert(tail_owned_choice_empty != std::string::npos);
    assert(tail_owned_choice_main != std::string::npos);

    auto tail_owned_choice_ready_ir = tail_call_owned_choice_cleanup_ir.substr(
        tail_owned_choice_ready,
        tail_owned_choice_empty - tail_owned_choice_ready
    );
    auto tail_owned_choice_ready_argument = tail_owned_choice_ready_ir.find("add i32 ");
    auto tail_owned_choice_ready_tag = tail_owned_choice_ready_ir.find(
        ".is_active = icmp eq i32 "
    );
    auto tail_owned_choice_ready_cleanup = tail_owned_choice_ready_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_owned_choice_ready_tag
    );
    auto tail_owned_choice_ready_call = tail_owned_choice_ready_ir.find(
        "musttail call i32 @target(i32 "
    );
    auto tail_owned_choice_ready_return = tail_owned_choice_ready_ir.find(
        "ret i32 ",
        tail_owned_choice_ready_call
    );
    assert(tail_owned_choice_ready_argument != std::string::npos);
    assert(tail_owned_choice_ready_tag != std::string::npos);
    assert(tail_owned_choice_ready_cleanup != std::string::npos);
    assert(tail_owned_choice_ready_call != std::string::npos);
    assert(tail_owned_choice_ready_return != std::string::npos);
    assert(tail_owned_choice_ready_argument < tail_owned_choice_ready_tag);
    assert(tail_owned_choice_ready_tag < tail_owned_choice_ready_cleanup);
    assert(tail_owned_choice_ready_cleanup < tail_owned_choice_ready_call);
    assert(tail_owned_choice_ready_call < tail_owned_choice_ready_return);
    assert(
        occurrence_count(
            tail_owned_choice_ready_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );

    auto tail_owned_choice_empty_ir = tail_call_owned_choice_cleanup_ir.substr(
        tail_owned_choice_empty,
        tail_owned_choice_main - tail_owned_choice_empty
    );
    auto tail_owned_choice_empty_argument = tail_owned_choice_empty_ir.find("add i32 ");
    auto tail_owned_choice_empty_tag = tail_owned_choice_empty_ir.find(
        ".is_active = icmp eq i32 "
    );
    auto tail_owned_choice_empty_cleanup = tail_owned_choice_empty_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_owned_choice_empty_tag
    );
    auto tail_owned_choice_empty_call = tail_owned_choice_empty_ir.find(
        "musttail call i32 @target(i32 "
    );
    auto tail_owned_choice_empty_return = tail_owned_choice_empty_ir.find(
        "ret i32 ",
        tail_owned_choice_empty_call
    );
    assert(tail_owned_choice_empty_argument != std::string::npos);
    assert(tail_owned_choice_empty_tag != std::string::npos);
    assert(tail_owned_choice_empty_cleanup != std::string::npos);
    assert(tail_owned_choice_empty_call != std::string::npos);
    assert(tail_owned_choice_empty_return != std::string::npos);
    assert(tail_owned_choice_empty_argument < tail_owned_choice_empty_tag);
    assert(tail_owned_choice_empty_tag < tail_owned_choice_empty_cleanup);
    assert(tail_owned_choice_empty_cleanup < tail_owned_choice_empty_call);
    assert(tail_owned_choice_empty_call < tail_owned_choice_empty_return);
    assert(
        occurrence_count(
            tail_owned_choice_empty_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );

    auto tail_call_owned_maybe_cleanup_path =
        fixtures / "tail_call_owned_maybe_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_owned_maybe_cleanup_path);
    auto tail_call_owned_maybe_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_owned_maybe_cleanup_path.string()
    );
    auto tail_owned_maybe_some = tail_call_owned_maybe_cleanup_ir.find(
        "define i32 @forward_some"
    );
    auto tail_owned_maybe_empty = tail_call_owned_maybe_cleanup_ir.find(
        "define i32 @forward_empty",
        tail_owned_maybe_some
    );
    auto tail_owned_maybe_main = tail_call_owned_maybe_cleanup_ir.find(
        "define i32 @main",
        tail_owned_maybe_empty
    );
    assert(tail_owned_maybe_some != std::string::npos);
    assert(tail_owned_maybe_empty != std::string::npos);
    assert(tail_owned_maybe_main != std::string::npos);

    auto tail_owned_maybe_some_ir = tail_call_owned_maybe_cleanup_ir.substr(
        tail_owned_maybe_some,
        tail_owned_maybe_empty - tail_owned_maybe_some
    );
    auto tail_owned_maybe_some_argument = tail_owned_maybe_some_ir.find("add i32 ");
    auto tail_owned_maybe_some_presence = tail_owned_maybe_some_ir.find(
        ".is_some = extractvalue { i1, { ptr, i64, i64 } }"
    );
    auto tail_owned_maybe_some_cleanup = tail_owned_maybe_some_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_owned_maybe_some_presence
    );
    auto tail_owned_maybe_some_call = tail_owned_maybe_some_ir.find(
        "musttail call i32 @target(i32 "
    );
    auto tail_owned_maybe_some_return = tail_owned_maybe_some_ir.find(
        "ret i32 ",
        tail_owned_maybe_some_call
    );
    assert(tail_owned_maybe_some_argument != std::string::npos);
    assert(tail_owned_maybe_some_presence != std::string::npos);
    assert(tail_owned_maybe_some_cleanup != std::string::npos);
    assert(tail_owned_maybe_some_call != std::string::npos);
    assert(tail_owned_maybe_some_return != std::string::npos);
    assert(tail_owned_maybe_some_argument < tail_owned_maybe_some_presence);
    assert(tail_owned_maybe_some_presence < tail_owned_maybe_some_cleanup);
    assert(tail_owned_maybe_some_cleanup < tail_owned_maybe_some_call);
    assert(tail_owned_maybe_some_call < tail_owned_maybe_some_return);
    assert(
        occurrence_count(
            tail_owned_maybe_some_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );

    auto tail_owned_maybe_empty_ir = tail_call_owned_maybe_cleanup_ir.substr(
        tail_owned_maybe_empty,
        tail_owned_maybe_main - tail_owned_maybe_empty
    );
    auto tail_owned_maybe_empty_argument = tail_owned_maybe_empty_ir.find("add i32 ");
    auto tail_owned_maybe_empty_presence = tail_owned_maybe_empty_ir.find(
        ".is_some = extractvalue { i1, { ptr, i64, i64 } }"
    );
    auto tail_owned_maybe_empty_cleanup = tail_owned_maybe_empty_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_owned_maybe_empty_presence
    );
    auto tail_owned_maybe_empty_call = tail_owned_maybe_empty_ir.find(
        "musttail call i32 @target(i32 "
    );
    auto tail_owned_maybe_empty_return = tail_owned_maybe_empty_ir.find(
        "ret i32 ",
        tail_owned_maybe_empty_call
    );
    assert(tail_owned_maybe_empty_argument != std::string::npos);
    assert(tail_owned_maybe_empty_presence != std::string::npos);
    assert(tail_owned_maybe_empty_cleanup != std::string::npos);
    assert(tail_owned_maybe_empty_call != std::string::npos);
    assert(tail_owned_maybe_empty_return != std::string::npos);
    assert(tail_owned_maybe_empty_argument < tail_owned_maybe_empty_presence);
    assert(tail_owned_maybe_empty_presence < tail_owned_maybe_empty_cleanup);
    assert(tail_owned_maybe_empty_cleanup < tail_owned_maybe_empty_call);
    assert(tail_owned_maybe_empty_call < tail_owned_maybe_empty_return);
    assert(
        occurrence_count(
            tail_owned_maybe_empty_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 1
    );

    auto tail_call_reverse_lexical_cleanup_path =
        fixtures / "tail_call_reverse_lexical_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_reverse_lexical_cleanup_path);
    auto tail_call_reverse_lexical_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + tail_call_reverse_lexical_cleanup_path.string()
    );
    auto tail_reverse_forward = tail_call_reverse_lexical_cleanup_ir.find(
        "define i32 @forward"
    );
    auto tail_reverse_main = tail_call_reverse_lexical_cleanup_ir.find(
        "define i32 @main",
        tail_reverse_forward
    );
    assert(tail_reverse_forward != std::string::npos);
    assert(tail_reverse_main != std::string::npos);
    auto tail_reverse_forward_ir = tail_call_reverse_lexical_cleanup_ir.substr(
        tail_reverse_forward,
        tail_reverse_main - tail_reverse_forward
    );
    auto tail_reverse_argument = tail_reverse_forward_ir.find("add i32 %value, 3");
    auto tail_reverse_maybe = tail_reverse_forward_ir.find(
        "%optional.maybe_dynamic_array_cleanup",
        tail_reverse_argument
    );
    auto tail_reverse_maybe_cleanup = tail_reverse_forward_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_reverse_maybe
    );
    auto tail_reverse_choice = tail_reverse_forward_ir.find(
        "%selected.choice_dynamic_array_cleanup",
        tail_reverse_maybe_cleanup
    );
    auto tail_reverse_choice_cleanup = tail_reverse_forward_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_reverse_choice
    );
    auto tail_reverse_record_cleanup = tail_reverse_forward_ir.find(
        "call void @__orison_owned_cleanup.BufferBox",
        tail_reverse_choice_cleanup
    );
    auto tail_reverse_call = tail_reverse_forward_ir.find(
        "musttail call i32 @target(i32 ",
        tail_reverse_record_cleanup
    );
    auto tail_reverse_return = tail_reverse_forward_ir.find("ret i32 ", tail_reverse_call);
    assert(tail_reverse_argument != std::string::npos);
    assert(tail_reverse_maybe != std::string::npos);
    assert(tail_reverse_maybe_cleanup != std::string::npos);
    assert(tail_reverse_choice != std::string::npos);
    assert(tail_reverse_choice_cleanup != std::string::npos);
    assert(tail_reverse_record_cleanup != std::string::npos);
    assert(tail_reverse_call != std::string::npos);
    assert(tail_reverse_return != std::string::npos);
    assert(tail_reverse_argument < tail_reverse_maybe);
    assert(tail_reverse_maybe < tail_reverse_maybe_cleanup);
    assert(tail_reverse_maybe_cleanup < tail_reverse_choice);
    assert(tail_reverse_choice < tail_reverse_choice_cleanup);
    assert(tail_reverse_choice_cleanup < tail_reverse_record_cleanup);
    assert(tail_reverse_record_cleanup < tail_reverse_call);
    assert(tail_reverse_call < tail_reverse_return);
    assert(
        occurrence_count(
            tail_reverse_forward_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    assert(
        occurrence_count(
            tail_reverse_forward_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 1
    );

    auto tail_call_interleaved_owned_cleanup_path =
        fixtures / "tail_call_interleaved_owned_cleanup_run.or";
    assert_cli_run_fixture_success(executable, tail_call_interleaved_owned_cleanup_path);
    auto tail_call_interleaved_owned_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        tail_call_interleaved_owned_cleanup_path.string()
    );
    auto tail_interleaved_forward = tail_call_interleaved_owned_cleanup_ir.find(
        "define i32 @forward"
    );
    auto tail_interleaved_main = tail_call_interleaved_owned_cleanup_ir.find(
        "define i32 @main",
        tail_interleaved_forward
    );
    assert(tail_interleaved_forward != std::string::npos);
    assert(tail_interleaved_main != std::string::npos);
    auto tail_interleaved_forward_ir = tail_call_interleaved_owned_cleanup_ir.substr(
        tail_interleaved_forward,
        tail_interleaved_main - tail_interleaved_forward
    );
    auto tail_interleaved_argument = tail_interleaved_forward_ir.find("add i32 %value, 3");
    auto tail_interleaved_second = tail_interleaved_forward_ir.find(
        "%second.dynamic_array_cleanup",
        tail_interleaved_argument
    );
    auto tail_interleaved_second_cleanup = tail_interleaved_forward_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_interleaved_second
    );
    auto tail_interleaved_record_cleanup = tail_interleaved_forward_ir.find(
        "call void @__orison_owned_cleanup.BufferBox",
        tail_interleaved_second_cleanup
    );
    auto tail_interleaved_first = tail_interleaved_forward_ir.find(
        "%first.dynamic_array_cleanup",
        tail_interleaved_record_cleanup
    );
    auto tail_interleaved_first_cleanup = tail_interleaved_forward_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        tail_interleaved_first
    );
    auto tail_interleaved_call = tail_interleaved_forward_ir.find(
        "musttail call i32 @target(i32 ",
        tail_interleaved_first_cleanup
    );
    auto tail_interleaved_return = tail_interleaved_forward_ir.find(
        "ret i32 ",
        tail_interleaved_call
    );
    assert(tail_interleaved_argument != std::string::npos);
    assert(tail_interleaved_second != std::string::npos);
    assert(tail_interleaved_second_cleanup != std::string::npos);
    assert(tail_interleaved_record_cleanup != std::string::npos);
    assert(tail_interleaved_first != std::string::npos);
    assert(tail_interleaved_first_cleanup != std::string::npos);
    assert(tail_interleaved_call != std::string::npos);
    assert(tail_interleaved_return != std::string::npos);
    assert(tail_interleaved_argument < tail_interleaved_second);
    assert(tail_interleaved_second < tail_interleaved_second_cleanup);
    assert(tail_interleaved_second_cleanup < tail_interleaved_record_cleanup);
    assert(tail_interleaved_record_cleanup < tail_interleaved_first);
    assert(tail_interleaved_first < tail_interleaved_first_cleanup);
    assert(tail_interleaved_first_cleanup < tail_interleaved_call);
    assert(tail_interleaved_call < tail_interleaved_return);
    assert(
        occurrence_count(
            tail_interleaved_forward_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 2
    );
    assert(
        occurrence_count(
            tail_interleaved_forward_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 1
    );

    auto nested_interleaved_owned_cleanup_path =
        fixtures / "nested_interleaved_owned_cleanup_run.or";
    assert_cli_run_fixture_success(executable, nested_interleaved_owned_cleanup_path);
    auto nested_interleaved_owned_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " + nested_interleaved_owned_cleanup_path.string()
    );
    auto nested_interleaved_evaluate = nested_interleaved_owned_cleanup_ir.find(
        "define i32 @evaluate"
    );
    auto nested_interleaved_main = nested_interleaved_owned_cleanup_ir.find(
        "define i32 @main",
        nested_interleaved_evaluate
    );
    assert(nested_interleaved_evaluate != std::string::npos);
    assert(nested_interleaved_main != std::string::npos);
    auto nested_interleaved_evaluate_ir = nested_interleaved_owned_cleanup_ir.substr(
        nested_interleaved_evaluate,
        nested_interleaved_main - nested_interleaved_evaluate
    );
    auto nested_interleaved_return_second = nested_interleaved_evaluate_ir.find(
        "%second.dynamic_array_cleanup"
    );
    auto nested_interleaved_return_record = nested_interleaved_evaluate_ir.find(
        "call void @__orison_owned_cleanup.BufferBox",
        nested_interleaved_return_second
    );
    auto nested_interleaved_return_first = nested_interleaved_evaluate_ir.find(
        "%first.dynamic_array_cleanup",
        nested_interleaved_return_record
    );
    auto nested_interleaved_return = nested_interleaved_evaluate_ir.find(
        "ret i32 7",
        nested_interleaved_return_first
    );
    auto nested_interleaved_backedge_second = nested_interleaved_evaluate_ir.find(
        "%second.dynamic_array_cleanup",
        nested_interleaved_return
    );
    auto nested_interleaved_backedge_record = nested_interleaved_evaluate_ir.find(
        "call void @__orison_owned_cleanup.BufferBox",
        nested_interleaved_backedge_second
    );
    auto nested_interleaved_backedge_first = nested_interleaved_evaluate_ir.find(
        "%first.dynamic_array_cleanup",
        nested_interleaved_backedge_record
    );
    auto nested_interleaved_backedge = nested_interleaved_evaluate_ir.find(
        "br label %while.condition.",
        nested_interleaved_backedge_first
    );
    assert(nested_interleaved_return_second != std::string::npos);
    assert(nested_interleaved_return_record != std::string::npos);
    assert(nested_interleaved_return_first != std::string::npos);
    assert(nested_interleaved_return != std::string::npos);
    assert(nested_interleaved_backedge_second != std::string::npos);
    assert(nested_interleaved_backedge_record != std::string::npos);
    assert(nested_interleaved_backedge_first != std::string::npos);
    assert(nested_interleaved_backedge != std::string::npos);
    assert(nested_interleaved_return_second < nested_interleaved_return_record);
    assert(nested_interleaved_return_record < nested_interleaved_return_first);
    assert(nested_interleaved_return_first < nested_interleaved_return);
    assert(nested_interleaved_return < nested_interleaved_backedge_second);
    assert(nested_interleaved_backedge_second < nested_interleaved_backedge_record);
    assert(nested_interleaved_backedge_record < nested_interleaved_backedge_first);
    assert(nested_interleaved_backedge_first < nested_interleaved_backedge);
    assert(
        occurrence_count(
            nested_interleaved_evaluate_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 4
    );
    assert(
        occurrence_count(
            nested_interleaved_evaluate_ir,
            "call void @__orison_owned_cleanup.BufferBox"
        ) == 2
    );

    auto nested_conditional_interleaved_cleanup_path =
        fixtures / "nested_conditional_interleaved_cleanup_run.or";
    assert_cli_run_fixture_success(executable, nested_conditional_interleaved_cleanup_path);
    auto nested_conditional_interleaved_cleanup_ir = read_command_output(
        executable.string() + " --emit-llvm " +
        nested_conditional_interleaved_cleanup_path.string()
    );
    auto nested_conditional_evaluate = nested_conditional_interleaved_cleanup_ir.find(
        "define i32 @evaluate"
    );
    auto nested_conditional_main = nested_conditional_interleaved_cleanup_ir.find(
        "define i32 @main",
        nested_conditional_evaluate
    );
    assert(nested_conditional_evaluate != std::string::npos);
    assert(nested_conditional_main != std::string::npos);
    auto nested_conditional_evaluate_ir = nested_conditional_interleaved_cleanup_ir.substr(
        nested_conditional_evaluate,
        nested_conditional_main - nested_conditional_evaluate
    );
    auto nested_conditional_return_last = nested_conditional_evaluate_ir.find(
        "%last.dynamic_array_cleanup"
    );
    auto nested_conditional_return_optional = nested_conditional_evaluate_ir.find(
        "%optional.maybe_dynamic_array_cleanup",
        nested_conditional_return_last
    );
    auto nested_conditional_return_middle = nested_conditional_evaluate_ir.find(
        "%middle.dynamic_array_cleanup",
        nested_conditional_return_optional
    );
    auto nested_conditional_return_selected = nested_conditional_evaluate_ir.find(
        "%selected.choice_dynamic_array_cleanup",
        nested_conditional_return_middle
    );
    auto nested_conditional_return_first = nested_conditional_evaluate_ir.find(
        "%first.dynamic_array_cleanup",
        nested_conditional_return_selected
    );
    auto nested_conditional_return = nested_conditional_evaluate_ir.find(
        "ret i32 7",
        nested_conditional_return_first
    );
    auto nested_conditional_backedge_last = nested_conditional_evaluate_ir.find(
        "%last.dynamic_array_cleanup",
        nested_conditional_return
    );
    auto nested_conditional_backedge_optional = nested_conditional_evaluate_ir.find(
        "%optional.maybe_dynamic_array_cleanup",
        nested_conditional_backedge_last
    );
    auto nested_conditional_backedge_middle = nested_conditional_evaluate_ir.find(
        "%middle.dynamic_array_cleanup",
        nested_conditional_backedge_optional
    );
    auto nested_conditional_backedge_selected = nested_conditional_evaluate_ir.find(
        "%selected.choice_dynamic_array_cleanup",
        nested_conditional_backedge_middle
    );
    auto nested_conditional_backedge_first = nested_conditional_evaluate_ir.find(
        "%first.dynamic_array_cleanup",
        nested_conditional_backedge_selected
    );
    auto nested_conditional_backedge = nested_conditional_evaluate_ir.find(
        "br label %while.condition.",
        nested_conditional_backedge_first
    );
    assert(nested_conditional_return_last != std::string::npos);
    assert(nested_conditional_return_optional != std::string::npos);
    assert(nested_conditional_return_middle != std::string::npos);
    assert(nested_conditional_return_selected != std::string::npos);
    assert(nested_conditional_return_first != std::string::npos);
    assert(nested_conditional_return != std::string::npos);
    assert(nested_conditional_backedge_last != std::string::npos);
    assert(nested_conditional_backedge_optional != std::string::npos);
    assert(nested_conditional_backedge_middle != std::string::npos);
    assert(nested_conditional_backedge_selected != std::string::npos);
    assert(nested_conditional_backedge_first != std::string::npos);
    assert(nested_conditional_backedge != std::string::npos);
    assert(nested_conditional_return_last < nested_conditional_return_optional);
    assert(nested_conditional_return_optional < nested_conditional_return_middle);
    assert(nested_conditional_return_middle < nested_conditional_return_selected);
    assert(nested_conditional_return_selected < nested_conditional_return_first);
    assert(nested_conditional_return_first < nested_conditional_return);
    assert(nested_conditional_return < nested_conditional_backedge_last);
    assert(nested_conditional_backedge_last < nested_conditional_backedge_optional);
    assert(nested_conditional_backedge_optional < nested_conditional_backedge_middle);
    assert(nested_conditional_backedge_middle < nested_conditional_backedge_selected);
    assert(nested_conditional_backedge_selected < nested_conditional_backedge_first);
    assert(nested_conditional_backedge_first < nested_conditional_backedge);
    assert(
        occurrence_count(
            nested_conditional_evaluate_ir,
            "call void @__orison_dynamic_array_deallocate"
        ) == 10
    );

    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_generic_function_dependent_same_width_integer.or",
        generic_pair_consumer_lines(
            {"    return consume_pair(Header([1, 2], 1), Pair(Header([1, 2], 1), 1 as Int16))"}
        )
    );
    }

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
