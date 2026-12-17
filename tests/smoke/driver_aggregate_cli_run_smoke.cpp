#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

namespace {

void assert_run_success(std::filesystem::path const& executable, std::filesystem::path const& source_path) {
    auto status = std::system((executable.string() + " run " + source_path.string()).c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

}  // namespace

auto main() -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root = original_temp_root /
        ("orison_driver_aggregate_cli_run_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto executable = std::filesystem::current_path().parent_path() / "tools" / "orisonc" / "orisonc";
    auto examples = std::filesystem::path(ORISON_SOURCE_DIR) / "examples";
    auto fixtures = std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures";
    constexpr auto run_examples = std::array<std::string_view, 72> {
        "local_aggregate_let.or",
        "local_inferred_record_let.or",
        "local_inferred_nested_record_let.or",
        "local_inferred_record_array_let.or",
        "local_inferred_array_let.or",
        "local_inferred_nested_array_let.or",
        "local_inferred_array_record_let.or",
        "local_inferred_nested_mixed_let.or",
        "local_branch_inferred_aggregate_let.or",
        "local_inferred_aggregate_reassignment.or",
        "local_branch_aggregate_reassignment.or",
        "local_switch_aggregate_reassignment.or",
        "local_branch_aggregate_field_assignment.or",
        "local_switch_aggregate_field_assignment.or",
        "local_branch_nested_array_assignment.or",
        "local_switch_nested_array_assignment.or",
        "exclusive_receiver_field_assignment_main.or",
        "exclusive_receiver_projection_assignment_main.or",
        "exclusive_receiver_dynamic_array_element_main.or",
        "exclusive_receiver_nested_dynamic_array_projection_main.or",
        "shared_receiver_dynamic_array_element_main.or",
        "local_nested_aggregate_let.or",
        "local_raw_aggregate_field_access.or",
        "local_raw_indexed_aggregate_field_access.or",
        "recur_dynamic_array_cleanup_main.or",
        "recur_local_and_parameter_cleanup_main.or",
        "recur_multiple_dynamic_array_cleanup_main.or",
        "recur_multiple_owned_parameters_main.or",
        "recur_nested_owned_choice_element_record_fields_main.or",
        "recur_nested_owned_record_fields_main.or",
        "recur_nested_owned_choice_parameter_main.or",
        "recur_owned_dynamic_array_cleanup_main.or",
        "recur_owned_choice_element_record_fixed_array_parameter_main.or",
        "recur_owned_choice_element_record_parameter_main.or",
        "recur_owned_choice_parameter_main.or",
        "recur_owned_choice_record_field_transfer_main.or",
        "recur_owned_choice_record_fixed_array_field_transfer_main.or",
        "runtime_indexed_typed_local_distinct_roots_main.or",
        "runtime_indexed_typed_local_same_root_disjoint_main.or",
        "runtime_indexed_typed_local_same_root_contextual_literals_main.or",
        "runtime_indexed_typed_local_same_root_direct_folded_main.or",
        "runtime_indexed_typed_local_same_root_folded_main.or",
        "runtime_indexed_typed_local_same_root_module_constants_main.or",
        "runtime_indexed_typed_local_same_root_narrow_local_arithmetic_main.or",
        "runtime_indexed_typed_local_same_root_widened_constants_main.or",
        "recur_heterogeneous_owned_choice_variants_element_main.or",
        "recur_mixed_active_choice_elements_main.or",
        "recur_multiple_owned_choice_variants_element_main.or",
        "recur_owned_choice_record_fixed_array_parameter_main.or",
        "recur_owned_choice_record_parameter_main.or",
        "recur_owned_parameter_nested_edges_main.or",
        "recur_owned_parameter_replacement_main.or",
        "recur_owned_element_record_parameter_main.or",
        "recur_owned_fixed_array_parameter_main.or",
        "recur_owned_record_parameter_main.or",
        "recur_owned_choice_payload_choice_element_main.or",
        "recur_owned_record_payload_choice_element_main.or",
        "recur_returned_mixed_choice_elements_main.or",
        "recur_three_owned_record_fields_main.or",
        "recur_two_owned_record_fields_main.or",
        "recur_trivial_choice_element_record_fixed_array_parameter_main.or",
        "recur_trivial_choice_element_record_parameter_main.or",
        "recur_trivial_choice_parameter_main.or",
        "recur_trivial_fixed_array_parameter_main.or",
        "recur_trivial_record_parameter_main.or",
        "recur_scalar_deep_nested_main.or",
        "recur_scalar_if_main.or",
        "recur_scalar_main.or",
        "recur_scalar_multistatement_main.or",
        "recur_scalar_multiple_main.or",
        "recur_scalar_nested_main.or",
        "recur_unit_main.or",
    };

    for (auto name : run_examples) {
        assert_run_success(executable, examples / name);
    }
    assert_run_success(executable, fixtures / "float_record_fixed_array_composition_run.or");
    assert_run_success(executable, fixtures / "float_choice_maybe_composition_run.or");
    assert_run_success(executable, fixtures / "float_control_flow_composition_run.or");
    assert_run_success(executable, fixtures / "float_loop_recur_composition_run.or");
    assert_run_success(executable, fixtures / "recur_local_owned_record_cleanup_run.or");

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
