#pragma once

#include "orison/lowering/aggregate_projection_access_plan.hpp"
#include "orison/lowering/computed_dynamic_array_cleanup_call.hpp"
#include "orison/lowering/computed_dynamic_array_cleanup_handoff.hpp"
#include "orison/lowering/consumed_descriptor_finalization.hpp"
#include "orison/lowering/dynamic_array_cleanup_capability.hpp"
#include "orison/lowering/dynamic_array_cleanup_metadata.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/lowering/module_symbol_registry.hpp"
#include "orison/lowering/ownership_transfer.hpp"

#include <cstddef>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

namespace orison::syntax {
struct StatementSyntax;
}

namespace orison::lowering {

struct MutableBinding {
    LoweredType type;
    std::string storage;
};

struct AddressableBinding {
    LoweredType type;
    std::string storage;
};

struct ConcurrencyBinding {
    std::string handle;
    std::string result_storage;
    LoweredType result_type;
    std::string result_source_type_name;
    std::size_t source_line = 0;
    bool handle_destroyed = false;
    bool resumed_ready = false;
};

struct ContinuingConcurrencyBranchState {
    std::unordered_map<std::string, ConcurrencyBinding> thread_bindings;
    std::unordered_map<std::string, ConcurrencyBinding> task_bindings;
    std::string exit_block;
};

struct LoopCarriedConcurrencyState {
    std::unordered_map<std::string, std::string> thread_handle_storages;
    std::unordered_map<std::string, std::string> task_handle_storages;
};

struct DeferredCleanupBlock {
    std::size_t line = 0;
    std::vector<syntax::StatementSyntax const*> statements;
};

struct DeferredCleanupScopeState {
    std::vector<DeferredCleanupBlock> blocks;
};

struct ConcurrencyBindingBaseline {
    std::size_t threads = 0;
    std::size_t tasks = 0;
};

struct LoopTargets {
    std::string break_target;
    std::string continue_target;
    std::size_t defer_cleanup_depth = 0;
    std::vector<ContinuingConcurrencyBranchState>* break_concurrency_states = nullptr;
    LoopCarriedConcurrencyState const* carried_concurrency_state = nullptr;
    ConcurrencyBindingBaseline concurrency_baseline;
};

struct ActiveOwnedLocal {
    std::string owner_name;
    std::string storage;
};

struct LoopWorkerStorage {
    std::size_t ordinal = 0;
    std::string environment;
    std::string result = "null";
};

struct FunctionLoweringState {
    std::unordered_map<std::string, LoweredExpression> immutable_bindings;
    std::unordered_map<std::string, std::string> immutable_integer_constant_values;
    std::unordered_map<std::string, MutableBinding> mutable_bindings;
    std::unordered_map<std::string, AddressableBinding> addressable_bindings;
    std::unordered_set<std::string> exclusive_receiver_bindings;
    std::unordered_map<std::string, ConcurrencyBinding> thread_bindings;
    std::unordered_map<std::string, ConcurrencyBinding> task_bindings;
    std::vector<std::string> thread_binding_order;
    std::vector<std::string> task_binding_order;
    std::unordered_map<std::string, std::string> source_type_names;
    std::vector<std::string> parameter_names;
    std::unordered_set<std::string> owned_recur_record_parameter_names;
    std::unordered_set<std::string> owned_recur_fixed_array_parameter_names;
    std::unordered_map<std::string, std::size_t> choice_cleanup_emission_counts;
    std::vector<DynamicArrayDescriptorCleanupPlan> dynamic_array_local_cleanup_plans;
    std::vector<DynamicArrayDescriptorCleanupPlan> dynamic_array_iterable_cleanup_owner_plans;
    std::vector<DynamicArrayCleanupObligation> emitted_dynamic_array_cleanup_obligations;
    std::vector<DynamicArrayCleanupSequencePlan> emitted_dynamic_array_cleanup_sequence_plans;
    std::vector<DynamicArrayCleanupSequenceVerification> emitted_dynamic_array_cleanup_sequence_verifications;
    std::vector<DynamicArrayCleanupEmissionCapability> emitted_dynamic_array_cleanup_emission_capabilities;
    std::vector<AggregateProjectionAccessPlan> aggregate_projection_access_plans;
    std::vector<ComputedDynamicArrayCleanupStateHandoff> computed_dynamic_array_inserted_cleanup_handoffs;
    std::vector<ComputedDynamicArrayCleanupCallOperands> computed_dynamic_array_cleanup_call_operands;
    std::vector<ConsumedDescriptorFinalizationPlan> consumed_descriptor_finalization_plans;
    std::vector<std::string> active_runtime_indexed_constructor_argument_keys;
    std::unordered_set<std::string> computed_dynamic_array_production_cleanup_authorized_owners;
    OwnershipTransferState ownership_transfers;
    std::vector<syntax::StatementSyntax const*> sibling_statements_after_current;
    syntax::StatementSyntax const* loop_cleanup_statement = nullptr;
    std::unordered_map<syntax::StatementSyntax const*, LoopWorkerStorage> loop_worker_storage;
    std::vector<syntax::StatementSyntax const*> function_statements_after_current;
    std::vector<std::string> function_entry_allocations;
    std::unordered_map<std::string, std::size_t> local_name_counts;
    std::vector<DeferredCleanupScopeState> defer_cleanup_scopes;
    std::vector<std::vector<std::string>> local_dynamic_array_cleanup_scope_baseline_storages;
    std::vector<ActiveOwnedLocal> active_owned_locals;
    std::vector<std::size_t> local_owned_scope_baselines;
    std::vector<std::string> pending_function_definitions;
    std::vector<GeneratedModuleSymbol> pending_generated_module_symbols;
    std::size_t next_temporary_index = 0;
    std::size_t next_block_index = 0;
    std::size_t next_concurrency_ordinal = 0;
    std::string computed_dynamic_array_for_unique_suffix;
    std::string current_block = "entry";
    std::vector<LoopTargets> loop_targets;

    auto concurrency_baseline() const -> ConcurrencyBindingBaseline {
        return {thread_binding_order.size(), task_binding_order.size()};
    }
};

}  // namespace orison::lowering
