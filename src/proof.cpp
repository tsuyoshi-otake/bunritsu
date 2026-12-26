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

void receive(void* data, const BunritsuDiagnostic* d) noexcept {
    auto& r = *static_cast<Receiver*>(data);
    if (r.invalid) return;
    if (!d || d->start > r.text.size() || d->length > r.text.size() - d->start ||
        d->category < 1 || d->category > 5 || !d->label || !d->reason || !d->code ||
        d->count > 3 || (d->count && !d->suggestions) ||
        d->guidance_count > 3 || (d->guidance_count && !d->guidance) ||
        d->severity < 1 || d->severity > 4 ||
        (!r.results.empty() && d->start < size_t(r.results.back().start))) {
        r.invalid = true;
        return;
    }
    try {
        Issue issue{long(d->start),long(d->start+d->length),d->category,wide(d->label),
            wide(d->reason),r.text.substr(d->start,d->length),{},wide(d->code),{},{}};
        for (size_t i = 0; i < d->count; ++i) issue.candidates.push_back(wide(d->suggestions[i]));
        if (!issue.candidates.empty()) issue.after=issue.candidates.front();
        else for (size_t i=0; i<d->guidance_count; ++i) issue.guidance.push_back(wide(d->guidance[i]));
        r.results.push_back(std::move(issue));
    } catch (...) {
        r.invalid = true;
    }
}
}

State analyze(const std::wstring& text, uint32_t profile, bool markdown, std::vector<Issue>& results) {
    results.clear();
    if (text.size() > LONG_MAX) return State::failed;
    static_assert(sizeof(wchar_t) == sizeof(uint16_t));
    std::vector<uint16_t> units(text.size());
    if (!units.empty()) std::memcpy(units.data(), text.data(), text.size() * sizeof(uint16_t));
    Receiver r{text, results};
    int status = bunritsu_proofread(units.data(), units.size(), profile, markdown, receive, &r);
    if (status < 0 || r.invalid) {
        results.clear();
        return State::failed;
    }
    return status ? State::partial : State::complete;
}
}
