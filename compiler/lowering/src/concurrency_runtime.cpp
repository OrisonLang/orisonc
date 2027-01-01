#include "orison/lowering/concurrency_runtime.hpp"

namespace orison::lowering {

auto concurrency_handle_llvm_type() -> std::string_view {
    return "ptr";
}

auto concurrency_runtime_call(
    ConcurrencyRuntimeOperation operation
) -> ConcurrencyRuntimeCall {
    switch (operation) {
    case ConcurrencyRuntimeOperation::spawn_thread:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_thread_spawn",
            .return_type = concurrency_handle_llvm_type(),
            .parameter_types = {"ptr", "ptr", "ptr", "i64", "ptr"},
        };
    case ConcurrencyRuntimeOperation::join_thread:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_thread_join",
            .return_type = "void",
            .parameter_types = {concurrency_handle_llvm_type()},
        };
    case ConcurrencyRuntimeOperation::spawn_task:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_task_spawn",
            .return_type = concurrency_handle_llvm_type(),
            .parameter_types = {"ptr", "ptr", "ptr", "i64", "ptr"},
        };
    case ConcurrencyRuntimeOperation::await_task:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_task_await",
            .return_type = "void",
            .parameter_types = {concurrency_handle_llvm_type()},
        };
    case ConcurrencyRuntimeOperation::register_continuation:
        return {"__orison_task_register_continuation", "i32", {"ptr", "ptr", "ptr"}};
    case ConcurrencyRuntimeOperation::complete_main:
        return {"__orison_async_main_complete", "void", {"ptr"}};
    case ConcurrencyRuntimeOperation::wait_main:
        return {"__orison_async_main_wait", "void", {"ptr"}};
    case ConcurrencyRuntimeOperation::destroy_handle:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_concurrency_handle_destroy",
            .return_type = "void",
            .parameter_types = {concurrency_handle_llvm_type()},
        };
    case ConcurrencyRuntimeOperation::spawn_failed:
        return ConcurrencyRuntimeCall {
            .symbol_name = "__orison_concurrency_spawn_failed",
            .return_type = "void",
            .parameter_types = {},
        };
    }
    return {};
}

}  // namespace orison::lowering
