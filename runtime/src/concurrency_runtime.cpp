#include <pthread.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

using OrisonConcurrencyEntry = void (*)(void* environment, void* result_storage);
using OrisonConcurrencyCleanup = void (*)(void* environment);
using OrisonResume = void (*)(void* frame);
using OrisonThreadEntry = void* (*)(void* start);

struct OrisonConcurrencyStart {
    OrisonConcurrencyEntry entry;
    OrisonConcurrencyCleanup cleanup;
    void* environment;
    void* result_storage;
};

struct OrisonConcurrencyHandle {
    pthread_t thread;
    bool running;
    bool task;
    bool queued;
    OrisonConcurrencyStart start;
    OrisonResume resume;
    void* frame;
    OrisonConcurrencyHandle* next;
};

struct OrisonDynamicArrayDescriptor {
    void* data;
    std::uint64_t length;
    std::uint64_t capacity;
};

auto orison_dynamic_array_byte_count(
    std::uint64_t element_size,
    std::uint64_t capacity
) -> std::size_t
{
    if (capacity == 0) {
        return 0;
    }
    if (element_size == 0) {
        std::abort();
    }
    auto const max_size = static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max());
    if (element_size > max_size / capacity) {
        std::abort();
    }
    return static_cast<std::size_t>(element_size * capacity);
}

#ifdef ORISON_RUNTIME_TESTING
bool force_thread_create_failure = false;

extern "C" auto __orison_runtime_test_force_thread_create_failure(bool force) -> void
{
    force_thread_create_failure = force;
}
#endif

auto orison_pthread_create(
    pthread_t* thread,
    pthread_attr_t const* attributes,
    OrisonThreadEntry entry,
    void* start
) -> int
{
#ifdef ORISON_RUNTIME_TESTING
    if (force_thread_create_failure) {
        return 1;
    }
#endif
    return pthread_create(thread, attributes, entry, start);
}

auto orison_concurrency_trampoline(void* raw_handle) -> void*
{
    auto const start = static_cast<OrisonConcurrencyHandle*>(raw_handle)->start;
    start.entry(start.environment, start.result_storage);
    if (start.cleanup != nullptr) {
        start.cleanup(start.environment);
    }

    return nullptr;
}

namespace {

constexpr unsigned worker_limit = 4;
pthread_t workers[worker_limit];
unsigned worker_count = 0;
unsigned outstanding = 0;
bool stopping = false;
thread_local bool task_worker = false;
pthread_mutex_t pool_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t work_available = PTHREAD_COND_INITIALIZER;
pthread_cond_t task_completed = PTHREAD_COND_INITIALIZER;
OrisonConcurrencyHandle* first = nullptr;
OrisonConcurrencyHandle* last = nullptr;

// Both new tasks and resumptions enter the FIFO under pool_lock.
auto queue_work(OrisonConcurrencyHandle* handle) -> void
{
    handle->queued = true;
    handle->next = nullptr;
    if (last) {
        last->next = handle;
    } else {
        first = handle;
    }
    last = handle;
    ++outstanding;
    pthread_cond_signal(&work_available);
}

// Called with the pool locked. Never run user code or cleanup under the lock.
auto run_queued_task(OrisonConcurrencyHandle* handle) -> void
{
    OrisonConcurrencyHandle* previous = nullptr;
    for (auto* current = first; current != handle; current = current->next) {
        previous = current;
    }
    if (previous) {
        previous->next = handle->next;
    } else {
        first = handle->next;
    }
    if (last == handle) {
        last = previous;
    }
    handle->queued = false;
    if (!handle->running) {
        // The continuation owns the completed handle and may destroy it.
        auto resume = handle->resume;
        auto* frame = handle->frame;
        pthread_mutex_unlock(&pool_lock);
        resume(frame);
        pthread_mutex_lock(&pool_lock);
        --outstanding;
        return;
    }
    pthread_mutex_unlock(&pool_lock);
    orison_concurrency_trampoline(handle);
    pthread_mutex_lock(&pool_lock);
    handle->running = false;
    --outstanding;
    if (handle->resume) {
        queue_work(handle);
    }
    pthread_cond_broadcast(&task_completed);
}

auto worker_main(void*) -> void*
{
    task_worker = true;
    pthread_mutex_lock(&pool_lock);
    for (;;) {
        if (first) {
            run_queued_task(first);
        } else if (stopping) {
            break;
        } else {
            pthread_cond_wait(&work_available, &pool_lock);
        }
    }
    pthread_mutex_unlock(&pool_lock);
    return nullptr;
}

auto stop_workers() -> void
{
    pthread_mutex_lock(&pool_lock);
    stopping = true;
    pthread_cond_broadcast(&work_available);
    pthread_mutex_unlock(&pool_lock);
    for (unsigned i = 0; i < worker_count; ++i) {
        pthread_join(workers[i], nullptr);
    }
}

auto enqueue_task(OrisonConcurrencyHandle* handle) -> bool
{
    pthread_mutex_lock(&pool_lock);
    if (!stopping && worker_count < worker_limit && outstanding >= worker_count &&
        orison_pthread_create(&workers[worker_count], nullptr, worker_main, nullptr) == 0) {
        if (worker_count == 0 && std::atexit(stop_workers) != 0) {
            std::abort();
        }
        ++worker_count;
    }
    if (stopping || worker_count == 0) {
        pthread_mutex_unlock(&pool_lock);
        return false;
    }
    queue_work(handle);
    pthread_mutex_unlock(&pool_lock);
    return true;
}

auto orison_concurrency_spawn(
    bool task,
    void* entry,
    void* environment,
    void* result_storage,
    std::uint64_t result_size,
    void* cleanup
) -> void*
{
    static_cast<void>(result_size);

    auto* handle = static_cast<OrisonConcurrencyHandle*>(std::calloc(1, sizeof(OrisonConcurrencyHandle)));
    if (handle != nullptr) {
        handle->start = {reinterpret_cast<OrisonConcurrencyEntry>(entry),
                         reinterpret_cast<OrisonConcurrencyCleanup>(cleanup), environment, result_storage};
        handle->task = task;
        handle->running = true;
        if (task ? enqueue_task(handle) :
                   orison_pthread_create(&handle->thread, nullptr, orison_concurrency_trampoline, handle) == 0) {
            return handle;
        }
        std::free(handle);
    }
    if (cleanup != nullptr) {
        reinterpret_cast<OrisonConcurrencyCleanup>(cleanup)(environment);
    }
    return nullptr;
}

}  // namespace

extern "C" auto __orison_thread_spawn(
    void* entry,
    void* environment,
    void* result_storage,
    std::uint64_t result_size,
    void* cleanup
) -> void*
{
    return orison_concurrency_spawn(false, entry, environment, result_storage, result_size, cleanup);
}

extern "C" auto __orison_thread_join(void* raw_handle) -> void
{
    auto* handle = static_cast<OrisonConcurrencyHandle*>(raw_handle);
    if (handle == nullptr || !handle->running) {
        return;
    }
    pthread_join(handle->thread, nullptr);
    handle->running = false;
}

extern "C" auto __orison_task_spawn(
    void* entry,
    void* environment,
    void* result_storage,
    std::uint64_t result_size,
    void* cleanup
) -> void*
{
    return orison_concurrency_spawn(true, entry, environment, result_storage, result_size, cleanup);
}

// Publish the fully initialized frame before calling. On success the caller
// relinquishes the frame and handle, even if resumption races with return.
extern "C" auto __orison_task_register_continuation(
    void* raw_handle, OrisonResume resume, void* frame
) -> std::int32_t
{
    auto* handle = static_cast<OrisonConcurrencyHandle*>(raw_handle);
    if (!handle || !handle->task || !resume) {
        return -1;
    }
    pthread_mutex_lock(&pool_lock);
    std::int32_t status = 0;
    if (handle->resume) {
        status = -1;
    } else if (handle->running) {
        handle->frame = frame;
        handle->resume = resume;
        status = 1;
    }
    pthread_mutex_unlock(&pool_lock);
    return status;
}

// Only the process entry thread waits. The frame starts with its i32 state.
extern "C" auto __orison_async_main_wait(std::int32_t* state) -> void
{
    pthread_mutex_lock(&pool_lock);
    while (*state != 2) {
        pthread_cond_wait(&task_completed, &pool_lock);
    }
    pthread_mutex_unlock(&pool_lock);
}

extern "C" auto __orison_async_main_complete(std::int32_t* state) -> void
{
    pthread_mutex_lock(&pool_lock);
    *state = 2;
    pthread_cond_broadcast(&task_completed);
    pthread_mutex_unlock(&pool_lock);
}

extern "C" auto __orison_task_await(void* raw_handle) -> void
{
    auto* handle = static_cast<OrisonConcurrencyHandle*>(raw_handle);
    if (!handle) {
        return;
    }
    pthread_mutex_lock(&pool_lock);
    // A saturated pool must still make progress on nested awaits and implicit waits.
    if (task_worker && handle->running && handle->queued) {
        run_queued_task(handle);
    }
    while (handle->running) {
        pthread_cond_wait(&task_completed, &pool_lock);
    }
    pthread_mutex_unlock(&pool_lock);
}

extern "C" auto __orison_concurrency_handle_destroy(void* raw_handle) -> void
{
    auto* handle = static_cast<OrisonConcurrencyHandle*>(raw_handle);
    if (handle == nullptr) {
        return;
    }
    if (handle->task) {
        __orison_task_await(handle);
    } else {
        __orison_thread_join(handle);
    }
    std::free(handle);
}

extern "C" auto __orison_concurrency_spawn_failed() -> void
{
    std::abort();
}

extern "C" auto __orison_dynamic_array_allocate(
    std::uint64_t element_size,
    std::uint64_t initial_capacity
) -> OrisonDynamicArrayDescriptor
{
    auto byte_count = orison_dynamic_array_byte_count(element_size, initial_capacity);
    if (byte_count == 0) {
        return OrisonDynamicArrayDescriptor {
            .data = nullptr,
            .length = 0,
            .capacity = 0,
        };
    }

    auto* data = std::calloc(1, byte_count);
    if (data == nullptr) {
        std::abort();
    }
    return OrisonDynamicArrayDescriptor {
        .data = data,
        .length = 0,
        .capacity = initial_capacity,
    };
}

extern "C" auto __orison_dynamic_array_grow(
    OrisonDynamicArrayDescriptor descriptor,
    std::uint64_t element_size,
    std::uint64_t next_capacity
) -> OrisonDynamicArrayDescriptor
{
    if (descriptor.length > descriptor.capacity || next_capacity < descriptor.length) {
        std::abort();
    }

    auto next_byte_count = orison_dynamic_array_byte_count(element_size, next_capacity);
    if (next_byte_count == 0) {
        std::free(descriptor.data);
        return OrisonDynamicArrayDescriptor {
            .data = nullptr,
            .length = 0,
            .capacity = 0,
        };
    }

    auto* next_data = std::calloc(1, next_byte_count);
    if (next_data == nullptr) {
        std::abort();
    }

    auto initialized_byte_count = orison_dynamic_array_byte_count(element_size, descriptor.length);
    if (initialized_byte_count != 0) {
        std::memcpy(next_data, descriptor.data, initialized_byte_count);
    }
    std::free(descriptor.data);

    return OrisonDynamicArrayDescriptor {
        .data = next_data,
        .length = descriptor.length,
        .capacity = next_capacity,
    };
}

extern "C" auto __orison_dynamic_array_deallocate(
    void* data,
    std::uint64_t element_size,
    std::uint64_t capacity
) -> void
{
    static_cast<void>(element_size);
    static_cast<void>(capacity);
    std::free(data);
}

extern "C" auto __orison_dynamic_array_bounds_failed() -> void
{
    std::abort();
}

extern "C" auto __orison_dynamic_array_capacity_failed() -> void
{
    std::abort();
}
