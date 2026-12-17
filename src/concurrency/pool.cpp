#include "railsync/concurrency/pool.hpp"
namespace rs {
Pool::Pool(size_t count, size_t bound) : capacity(bound) {
    if (!count || !bound)
        throw std::invalid_argument("Pool sizes must be positive");
    workers.reserve(count);
    try {
        for (size_t i = 0; i < count; ++i)
            workers.emplace_back([this] { work(); });
    } catch (...) {
        close();
        for (auto& worker : workers)
            worker.join();
        throw;
    }
}
bool Pool::submit(Task task) {
    {
        std::lock_guard lock(mutex);
        if (!task.valid() || stopping || tasks.size() >= capacity)
            return false;
        tasks.push(std::move(task));
    }
    ready.notify_one();
    return true;
}
void Pool::close() {
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    ready.notify_all();
}
Pool::~Pool() {
    close();
    for (auto& worker : workers)
        worker.join();
}
void Pool::work() {
    while (true) {
        Task task;
        {
            std::unique_lock lock(mutex);
            ready.wait(lock, [this] { return stopping || !tasks.empty(); });
            if (tasks.empty())
                return;
            task = std::move(tasks.front());
            tasks.pop();
        }
        // packaged_task delivers application exceptions to its future.
        task();
    }
}
} // namespace rs
