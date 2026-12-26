#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bunritsu {
struct Issue {
    long start, end;
    unsigned category;
    std::wstring label, reason, before, after;
    std::wstring code;
    std::vector<std::wstring> candidates;
    std::vector<std::wstring> guidance;
    size_t choiceCount() const { return candidates.empty() ? guidance.size() : candidates.size(); }
};
enum class State { complete, partial, failed };

// 原稿の位置は Rich Edit と同じ UTF-16。段落区切りは CR 1 個で表す。
State analyze(const std::wstring& text, uint32_t profile, bool markdown, std::vector<Issue>& results);
}
