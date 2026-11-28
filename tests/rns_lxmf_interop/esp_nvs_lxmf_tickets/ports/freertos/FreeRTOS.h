#pragma once
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using UBaseType_t = unsigned;
using BaseType_t = int;
using StackType_t = uint32_t;
// Host-only controls. Actual target sizes come from the real SDK ABI probe.
struct StaticTask_t
{
    uint8_t bytes[64];
};
struct StaticQueue_t
{
    uint8_t bytes[80];
};
constexpr BaseType_t pdPASS = 1;
constexpr uint32_t portMAX_DELAY = UINT32_MAX;
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED \
    {                                \
    }
inline thread_local unsigned critical_depth = 0;
inline void portENTER_CRITICAL(portMUX_TYPE* mux)
{
    mux->lock();
    ++critical_depth;
}
inline void portEXIT_CRITICAL(portMUX_TYPE* mux)
{
    --critical_depth;
    mux->unlock();
}

namespace kernel_port
{
struct Shutdown
{
};
struct Queue
{
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<uint8_t> bytes;
    size_t width, depth, head = 0, count = 0;
    bool closed = false;
    Queue(size_t n, size_t w) : bytes(n * w), width(w), depth(n) {}
};
struct Task
{
    std::thread thread;
};
inline std::vector<std::unique_ptr<Queue>> queues;
inline std::vector<std::unique_ptr<Task>> tasks;
inline std::atomic<unsigned> received{0};
// Declare after the tested owner so worker threads are joined before it dies.
struct Lifetime
{
    Lifetime()
    {
        assert(tasks.empty() && queues.empty());
        received = 0;
    }
    ~Lifetime()
    {
        for (auto& queue : queues)
        {
            std::lock_guard<std::mutex> lock(queue->mutex);
            queue->closed = true;
            queue->changed.notify_all();
        }
        for (auto& task : tasks) task->thread.join();
        tasks.clear();
        queues.clear();
    }
};
} // namespace kernel_port

using QueueHandle_t = kernel_port::Queue*;
using TaskHandle_t = kernel_port::Task*;
inline QueueHandle_t xQueueCreate(unsigned depth, unsigned width)
{
    kernel_port::queues.push_back(std::make_unique<kernel_port::Queue>(depth, width));
    return kernel_port::queues.back().get();
}
inline BaseType_t xQueueSend(QueueHandle_t queue, const void* event, uint32_t timeout)
{
    assert(timeout == 0);
    std::lock_guard<std::mutex> lock(queue->mutex);
    if (queue->closed || queue->count == queue->depth) return 0;
    std::memcpy(queue->bytes.data() + ((queue->head + queue->count) % queue->depth) * queue->width,
                event, queue->width);
    ++queue->count;
    queue->changed.notify_one();
    return pdPASS;
}
inline BaseType_t xQueueReceive(QueueHandle_t queue, void* event, uint32_t timeout)
{
    assert(timeout == portMAX_DELAY);
    std::unique_lock<std::mutex> lock(queue->mutex);
    queue->changed.wait(lock, [&]
                        { return queue->closed || queue->count; });
    if (queue->closed) throw kernel_port::Shutdown{};
    std::memcpy(event, queue->bytes.data() + queue->head * queue->width, queue->width);
    queue->head = (queue->head + 1) % queue->depth;
    --queue->count;
    ++kernel_port::received;
    return pdPASS;
}
inline BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char*, uint32_t stack,
                                          void* context, UBaseType_t, TaskHandle_t* output, BaseType_t)
{
    assert(stack == 8192);
    auto task = std::make_unique<kernel_port::Task>();
    *output = task.get();
    task->thread = std::thread([=]
                               {
        try { entry(context); }
        catch (const kernel_port::Shutdown&) {} });
    kernel_port::tasks.push_back(std::move(task));
    return pdPASS;
}
inline UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 1024; }
