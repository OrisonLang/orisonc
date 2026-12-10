#pragma once

#include "orison/lowering/function_lowering_state.hpp"

#include <string>
#include <unordered_map>

namespace orison::lowering {

class BranchBindingScope {
public:
    explicit BranchBindingScope(FunctionLoweringState& state);
    ~BranchBindingScope() noexcept;

    BranchBindingScope(BranchBindingScope const&) = delete;
    auto operator=(BranchBindingScope const&) -> BranchBindingScope& = delete;
    BranchBindingScope(BranchBindingScope&&) = delete;
    auto operator=(BranchBindingScope&&) -> BranchBindingScope& = delete;

    void reset();
    void commit_ownership_transfers(OwnershipTransferState transfers);
    [[nodiscard]] auto saved_ownership_transfers() const -> OwnershipTransferState const&;

private:
    FunctionLoweringState& state_;
    std::unordered_map<std::string, LoweredExpression> saved_immutable_bindings_;
    std::unordered_map<std::string, std::string> saved_immutable_integer_constant_values_;
    std::unordered_map<std::string, MutableBinding> saved_mutable_bindings_;
    std::unordered_map<std::string, AddressableBinding> saved_addressable_bindings_;
    std::unordered_map<std::string, std::string> saved_source_type_names_;
    std::vector<DynamicArrayDescriptorCleanupPlan> saved_dynamic_array_local_cleanup_plans_;
    std::vector<ActiveOwnedAggregateLocal> saved_active_owned_aggregate_locals_;
    OwnershipTransferState saved_ownership_transfers_;
};

}  // namespace orison::lowering
