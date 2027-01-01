#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <latch>
#include <thread>

extern "C" auto __orison_thread_spawn(
    void* entry,
    void* environment,
    void* result_storage,
    std::uint64_t result_size,
    void* cleanup
) -> void*;
extern "C" auto __orison_thread_join(void* handle) -> void;
extern "C" auto __orison_task_spawn(
    void* entry,
    void* environment,
    void* result_storage,
    std::uint64_t result_size,
    void* cleanup
) -> void*;
extern "C" auto __orison_task_await(void* handle) -> void;
extern "C" auto __orison_task_register_continuation(
    void* handle, void (*resume)(void*), void* frame
) -> std::int32_t;
extern "C" auto __orison_concurrency_handle_destroy(void* handle) -> void;
extern "C" auto __orison_runtime_test_force_thread_create_failure(bool force) -> void;

auto add_one_entry(void* environment, void* result_storage) -> void
{
    auto* input = static_cast<std::int64_t*>(environment);
    auto* output = static_cast<std::int64_t*>(result_storage);
    *output = *input + 1;
}

auto write_flag_entry(void* environment, void* result_storage) -> void
{
    static_cast<void>(result_storage);
    auto* flag = static_cast<int*>(environment);
    *flag = 1;
}

struct CleanupEnvironment {
    int entry_ran;
    int cleanup_ran;
};

auto cleanup_entry(void* environment, void* result_storage) -> void
{
    static_cast<void>(result_storage);
    auto* state = static_cast<CleanupEnvironment*>(environment);
    state->entry_ran = 1;
}

auto cleanup_callback(void* environment) -> void
{
    auto* state = static_cast<CleanupEnvironment*>(environment);
    assert(state->entry_ran == 1);
    ++state->cleanup_ran;
}

auto cleanup_after_spawn_failure(void* environment) -> void
{
    auto* state = static_cast<CleanupEnvironment*>(environment);
    assert(state->entry_ran == 0);
    ++state->cleanup_ran;
}

template <typename Function>
auto abi_pointer(Function function) -> void*
{
    return reinterpret_cast<void*>(function);
}

auto test_thread_join_result_and_destroy() -> void
{
    std::int64_t environment = 41;
    std::int64_t result = 0;
    void* handle = __orison_thread_spawn(abi_pointer(add_one_entry), &environment, &result, sizeof(result), nullptr);
    assert(handle != nullptr);

    __orison_thread_join(handle);
    assert(result == 42);
    __orison_concurrency_handle_destroy(handle);
}

auto test_task_await_result_and_destroy() -> void
{
    std::int64_t environment = 6;
    std::int64_t result = 0;
    void* handle = __orison_task_spawn(abi_pointer(add_one_entry), &environment, &result, sizeof(result), nullptr);
    assert(handle != nullptr);

    __orison_task_await(handle);
    assert(result == 7);
    __orison_concurrency_handle_destroy(handle);
}

auto test_abandoned_handle_destroy_waits() -> void
{
    int flag = 0;
    void* handle = __orison_thread_spawn(abi_pointer(write_flag_entry), &flag, nullptr, 0, nullptr);
    assert(handle != nullptr);

    __orison_concurrency_handle_destroy(handle);
    assert(flag == 1);
}

auto test_cleanup_runs_after_thread_entry() -> void
{
    CleanupEnvironment environment = {0, 0};
    void* handle = __orison_thread_spawn(
        abi_pointer(cleanup_entry),
        &environment,
        nullptr,
        0,
        abi_pointer(cleanup_callback)
    );
    assert(handle != nullptr);

    __orison_thread_join(handle);
    assert(environment.entry_ran == 1);
    assert(environment.cleanup_ran == 1);
    __orison_concurrency_handle_destroy(handle);
}

auto test_cleanup_runs_before_abandoned_destroy_returns() -> void
{
    CleanupEnvironment environment = {0, 0};
    void* handle =
        __orison_task_spawn(abi_pointer(cleanup_entry), &environment, nullptr, 0, abi_pointer(cleanup_callback));
    assert(handle != nullptr);

    __orison_concurrency_handle_destroy(handle);
    assert(environment.entry_ran == 1);
    assert(environment.cleanup_ran == 1);
}

auto test_cleanup_runs_on_spawn_setup_failure() -> void
{
    CleanupEnvironment environment = {0, 0};
    __orison_runtime_test_force_thread_create_failure(true);
    void* handle = __orison_thread_spawn(
        abi_pointer(cleanup_entry),
        &environment,
        nullptr,
        0,
        abi_pointer(cleanup_after_spawn_failure)
    );
    __orison_runtime_test_force_thread_create_failure(false);

    assert(handle == nullptr);
    assert(environment.entry_ran == 0);
    assert(environment.cleanup_ran == 1);
}

auto nested_entry(void* environment, void* result_storage) -> void
{
    CleanupEnvironment abandoned {};
    auto* first = __orison_task_spawn(
        abi_pointer(cleanup_entry), &abandoned, nullptr, 0, abi_pointer(cleanup_callback));
    auto* second = __orison_task_spawn(
        abi_pointer(add_one_entry), environment, result_storage, sizeof(std::int64_t), nullptr);
    assert(first && second);
    __orison_task_await(second);
    __orison_concurrency_handle_destroy(second);
    __orison_concurrency_handle_destroy(first);
    assert(abandoned.entry_ran == 1 && abandoned.cleanup_ran == 1);
}

struct ResumeFrame {
    void* child = nullptr;
    std::int64_t input = 41;
    std::int64_t result = 0;
    int calls = 0;
    bool parent_returned = false;
    bool cleaned = false;
    std::latch done {1};
};

auto resume_parent(void* raw) -> void
{
    auto& frame = *static_cast<ResumeFrame*>(raw);
    assert(frame.parent_returned && frame.cleaned && frame.result == 42);
    ++frame.calls;
    __orison_concurrency_handle_destroy(frame.child);
    frame.done.count_down();
}

auto suspend_parent(void* raw, void*) -> void
{
    auto& frame = *static_cast<ResumeFrame*>(raw);
    auto child = +[](void* raw, void* result) {
        auto& frame = *static_cast<ResumeFrame*>(raw);
        assert(frame.parent_returned);
        add_one_entry(&frame.input, result);
    };
    auto cleanup = +[](void* raw) {
        static_cast<ResumeFrame*>(raw)->cleaned = true;
    };
    frame.child = __orison_task_spawn(
        abi_pointer(child), raw, &frame.result, sizeof(frame.result), abi_pointer(cleanup));
    assert(frame.child);
    auto status = __orison_task_register_continuation(frame.child, resume_parent, raw);
    assert(status == 1);
    // With one worker the child cannot start until this entry returns.
    auto duplicate = __orison_task_register_continuation(frame.child, resume_parent, nullptr);
    assert(duplicate == -1);
}

auto test_registration_completion_order() -> void
{
    for (int i = 0; i < 64; ++i) {
        ResumeFrame frame;
        frame.parent_returned = true;
        frame.cleaned = true;
        frame.child = __orison_task_spawn(
            abi_pointer(add_one_entry), &frame.input, &frame.result, sizeof(frame.result), nullptr);
        assert(frame.child);
        if (i == 0) {
            __orison_task_await(frame.child);
        }
        auto status = __orison_task_register_continuation(frame.child, resume_parent, &frame);
        assert(status == 0 || status == 1);
        if (i == 0) {
            assert(status == 0);
        }
        if (status == 0) {
            assert(frame.result == 42 && frame.calls == 0);
            __orison_concurrency_handle_destroy(frame.child);
        } else {
            frame.done.wait();
            assert(frame.calls == 1);
        }
    }
}

auto test_task_pool_startup_and_single_worker_progress() -> void
{
    CleanupEnvironment failed {};
    __orison_runtime_test_force_thread_create_failure(true);
    auto* handle = __orison_task_spawn(
        abi_pointer(cleanup_entry), &failed, nullptr, 0, abi_pointer(cleanup_after_spawn_failure));
    assert(!handle && failed.entry_ran == 0 && failed.cleanup_ran == 1);
    __orison_runtime_test_force_thread_create_failure(false);

    // Start one worker, then disallow any further native thread creation.
    test_task_await_result_and_destroy();
    __orison_runtime_test_force_thread_create_failure(true);
    std::int64_t input = 41;
    std::int64_t result = 0;
    handle = __orison_task_spawn(abi_pointer(nested_entry), &input, &result, sizeof(result), nullptr);
    assert(handle);
    __orison_task_await(handle);
    assert(result == 42);
    __orison_concurrency_handle_destroy(handle);
    ResumeFrame frame;
    auto mark_returned = +[](void* raw) {
        static_cast<ResumeFrame*>(raw)->parent_returned = true;
    };
    handle = __orison_task_spawn(abi_pointer(suspend_parent), &frame, nullptr, 0, abi_pointer(mark_returned));
    assert(handle);
    __orison_concurrency_handle_destroy(handle);
    frame.done.wait();
    assert(frame.calls == 1);
    __orison_runtime_test_force_thread_create_failure(false);
}

auto test_task_burst_reuses_workers() -> void
{
    std::latch release {1};
    std::array<std::thread::id, 32> ids {};
    std::array<void*, 32> handles {};
    auto entry = +[](void* environment, void* result) {
        static_cast<std::latch*>(environment)->wait();
        *static_cast<std::thread::id*>(result) = std::this_thread::get_id();
    };
    for (std::size_t i = 0; i < handles.size(); ++i) {
        handles[i] = __orison_task_spawn(abi_pointer(entry), &release, &ids[i], sizeof(ids[i]), nullptr);
        assert(handles[i]);
    }
    release.count_down();
    for (auto* handle : handles) {
        __orison_concurrency_handle_destroy(handle);
    }
    std::sort(ids.begin(), ids.end());
    assert(ids.front() != std::thread::id {});
    assert(std::unique(ids.begin(), ids.end()) - ids.begin() <= 4);
}

auto main() -> int
{
    test_thread_join_result_and_destroy();
    test_task_pool_startup_and_single_worker_progress();
    test_task_burst_reuses_workers();
    test_registration_completion_order();
    test_abandoned_handle_destroy_waits();
    test_cleanup_runs_after_thread_entry();
    test_cleanup_runs_before_abandoned_destroy_returns();
    test_cleanup_runs_on_spawn_setup_failure();
    return 0;
}
