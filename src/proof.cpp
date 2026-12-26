#include "proof.h"
#include "bunritsu.h"
#include <windows.h>
#include <cstring>
#include <stdexcept>

namespace bunritsu {
namespace {
std::wstring wide(const char* value) {
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, -1, nullptr, 0);
    if (!size) throw std::runtime_error("UTF-8");
    std::wstring out(size, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, -1, out.data(), size))
        throw std::runtime_error("UTF-8");
    out.pop_back();
    return out;
}

struct Receiver {
    const std::wstring& text;
    std::vector<Issue>& results;
    bool invalid = false;
};

void receive(void* data, size_t start, size_t length, uint32_t category,
             const char* label, const char* reason, const char* replacement) noexcept {
    auto& r = *static_cast<Receiver*>(data);
    if (r.invalid) return;
    if (start > r.text.size() || !length || length > r.text.size() - start ||
        category < 1 || category > 5 || !label || !reason || !replacement ||
        (!r.results.empty() && start < size_t(r.results.back().end))) {
        r.invalid = true;
        return;
    }
    try {
        r.results.push_back({long(start), long(start + length), category,
            wide(label), wide(reason), r.text.substr(start, length), wide(replacement)});
    } catch (...) {
        r.invalid = true;
    }
}
}

bool analyze(const std::wstring& text, uint32_t profile, std::vector<Issue>& results) {
    results.clear();
    if (text.size() > LONG_MAX) return false;
    static_assert(sizeof(wchar_t) == sizeof(uint16_t));
    std::vector<uint16_t> units(text.size());
    if (!units.empty()) std::memcpy(units.data(), text.data(), text.size() * sizeof(uint16_t));
    Receiver r{text, results};
    if (bunritsu_analyze(units.data(), units.size(), profile, receive, &r) || r.invalid) {
        results.clear();
        return false;
    }
    return true;
}
}
