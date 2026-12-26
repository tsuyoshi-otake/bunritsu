#include "worker.h"
#include "bunritsu.h"

namespace bunritsu {
Worker::~Worker() { stop(); }

void Worker::stop() {
    {
        std::lock_guard lock(mutex);
        stopping = true;
        waiting.reset();
        finished.reset();
    }
    signal.notify_all();
    if (thread.joinable()) thread.join();
}
void Worker::submit(HWND receiver, Request request) {
    std::lock_guard lock(mutex);
    if (stopping) return;
    if (!thread.joinable()) thread = std::thread(&Worker::run,this,receiver);
    waiting.emplace(std::move(request));
    finished.reset();
    signal.notify_all();
}
std::optional<Result> Worker::take(std::chrono::milliseconds wait) {
    std::unique_lock lock(mutex);
    if (wait.count()) signal.wait_for(lock,wait,[&] {return stopping || finished.has_value();});
    std::optional<Result> result;
    result.swap(finished);
    return result;
}
void Worker::run(HWND receiver) {
    bool warm = false;
    std::unique_lock lock(mutex);
    while (!stopping) {
        const auto pending = [&] {return stopping || waiting.has_value();};
        if (warm && !signal.wait_for(lock,std::chrono::seconds(30),pending)) {
            lock.unlock();
            bunritsu_release_models();
            warm = false;
            lock.lock();
            continue;
        }
        signal.wait(lock,pending);
        if (stopping) break;
        Request job = std::move(*waiting);
        waiting.reset();
        lock.unlock();
        Result result{job.revision, job.from, job.reveal, State::failed, {}};
        try {
            result.state = analyze(job.text, job.profile, job.markdown, result.issues);
        } catch (...) {
            result.issues.clear();
        }
        warm = true;
        lock.lock();
        if (!stopping && !waiting) {
            finished.emplace(std::move(result));
            signal.notify_all();
            PostMessageW(receiver,ready,0,0);
        }
    }
    lock.unlock();
    if (warm) bunritsu_release_models();
}
}
