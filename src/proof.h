#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bunritsu {
struct Issue {
    long start, end;
    unsigned category;
    std::wstring label, reason, before, after;
};

// 原稿の位置は Rich Edit と同じ UTF-16。段落区切りは CR 1 個で表す。
bool analyze(const std::wstring& text, uint32_t profile, std::vector<Issue>& results);
}
