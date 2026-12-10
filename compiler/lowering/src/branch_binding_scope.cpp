#include "orison/lowering/branch_binding_scope.hpp"

#include <utility>

namespace orison::lowering {

BranchBindingScope::BranchBindingScope(FunctionLoweringState& state)
    : state_(state),
      saved_immutable_bindings_(state.immutable_bindings),
      saved_immutable_integer_constant_values_(state.immutable_integer_constant_values),
      saved_mutable_bindings_(state.mutable_bindings),
      saved_addressable_bindings_(state.addressable_bindings),
      saved_source_type_names_(state.source_type_names),
      saved_dynamic_array_local_cleanup_plans_(state.dynamic_array_local_cleanup_plans),
      saved_active_owned_aggregate_locals_(state.active_owned_aggregate_locals),
      saved_ownership_transfers_(state.ownership_transfers) {}

BranchBindingScope::~BranchBindingScope() noexcept {
    state_.immutable_bindings.swap(saved_immutable_bindings_);
    state_.immutable_integer_constant_values.swap(saved_immutable_integer_constant_values_);
    state_.mutable_bindings.swap(saved_mutable_bindings_);
    state_.addressable_bindings.swap(saved_addressable_bindings_);
    state_.source_type_names.swap(saved_source_type_names_);
    state_.dynamic_array_local_cleanup_plans.swap(saved_dynamic_array_local_cleanup_plans_);
    state_.active_owned_aggregate_locals.swap(saved_active_owned_aggregate_locals_);
    std::swap(state_.ownership_transfers, saved_ownership_transfers_);
}

void BranchBindingScope::reset() {
    state_.immutable_bindings = saved_immutable_bindings_;
    state_.immutable_integer_constant_values = saved_immutable_integer_constant_values_;
    state_.mutable_bindings = saved_mutable_bindings_;
    state_.addressable_bindings = saved_addressable_bindings_;
    state_.source_type_names = saved_source_type_names_;
    state_.dynamic_array_local_cleanup_plans = saved_dynamic_array_local_cleanup_plans_;
    state_.active_owned_aggregate_locals = saved_active_owned_aggregate_locals_;
    state_.ownership_transfers = saved_ownership_transfers_;
}

void BranchBindingScope::commit_ownership_transfers(
    OwnershipTransferState transfers
) {
    saved_ownership_transfers_ = std::move(transfers);
    state_.ownership_transfers = saved_ownership_transfers_;
}

auto BranchBindingScope::saved_ownership_transfers() const -> OwnershipTransferState const& {
    return saved_ownership_transfers_;
}

}  // namespace orison::lowering
