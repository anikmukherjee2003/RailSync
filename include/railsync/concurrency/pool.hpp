#pragma once
#include <condition_variable>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
namespace rs {
class Pool {
    using Task = std::packaged_task<void()>;
    std::mutex mutex;
    std::condition_variable ready;
    std::queue<Task> tasks;
    size_t capacity;
    bool stopping = false;
    std::vector<std::thread> workers;
    void work();

  public:
    Pool(size_t count, size_t bound);
    ~Pool();
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    bool submit(Task task);
    void close();
};
} // namespace rs
