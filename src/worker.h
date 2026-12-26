#pragma once
#include "proof.h"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <windows.h>

namespace bunritsu {
struct Request {
    std::wstring text;
    uint32_t profile;
    bool markdown;
    uint64_t revision;
    long from;
    bool reveal;
};
struct Result {
    uint64_t revision;
    long from;
    bool reveal;
    State state;
    std::vector<Issue> issues;
};

// 実行中1件と次に処理する最新版1件だけを保持し、通知には原稿を載せない。
class Worker {
public:
    static constexpr UINT ready = WM_APP + 2;
    ~Worker();
    void submit(HWND receiver, Request request);
    std::optional<Result> take(std::chrono::milliseconds wait = {});
    void stop();
private:
    std::mutex mutex;
    std::condition_variable signal;
    std::thread thread;
    bool stopping = false;
    std::optional<Request> waiting;
    std::optional<Result> finished;
    void run(HWND receiver);
};
}
