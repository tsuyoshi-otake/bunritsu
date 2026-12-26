#include "window.h"
#include <psapi.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>

namespace bunritsu {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// 既存のファイルは開かない。失敗時は今回作成したハンドルだけを削除対象にする。
class Output {
    HANDLE file;
    bool committed = false;
public:
    explicit Output(const std::filesystem::path& path)
        : file(CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ, nullptr,
                          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    ~Output() {
        if (!valid()) return;
        if (!committed) {
            FILE_DISPOSITION_INFO remove{TRUE};
            SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
        }
        CloseHandle(file);
    }
    bool valid() const { return file != INVALID_HANDLE_VALUE; }
    bool write(std::string_view bytes) const {
        if (bytes.size() > std::numeric_limits<DWORD>::max()) return false;
        DWORD written = 0;
        return WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
            && written == bytes.size();
    }
    bool flush() const { return FlushFileBuffers(file) != FALSE; }
    void commit() { committed = true; }
};

bool decode(std::string_view bytes, std::wstring& text) {
    if (bytes.empty()) {
        text.clear();
        return true;
    }
    if (bytes.size() > std::numeric_limits<int>::max()) return false;
    const int size = static_cast<int>(bytes.size());
    const int units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size, nullptr, 0);
    if (units <= 0 || units > 4 * 1024 * 1024) return false;
    text.resize(units);
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size,
                               text.data(), units) == units;
}

// 先頭の二つのタブだけが区切り。本文中のタブはそのまま Rich Edit に渡す。
bool parse(std::string_view row, std::string& key, uint32_t& profile, std::wstring& text) {
    if (row.ends_with('\r')) row.remove_suffix(1);
    const auto sep = row.find('\t');
    if (!sep || sep == row.npos || row.size() - sep < 3 || row[sep + 2] != '\t' ||
        row[sep + 1] < '0' || row[sep + 1] > '3' ||
        row.find('\0') != row.npos || row.find('\r') != row.npos) return false;
    const auto id = row.substr(0, sep);
    std::wstring validated;
    if (!decode(id, validated) || !decode(row.substr(sep + 3), text)) return false;
    profile = static_cast<uint32_t>(row[sep + 1] - '0');
    if (id.find_first_of(",\"") == id.npos) {
        key.assign(id);
    } else {
        key = "\"";
        for (char c : id) {
            if (c == '"') key += '"';
            key += c;
        }
        key += '"';
    }
    return true;
}
}

int Window::test(const std::wstring& preview) try {
    if (preview.empty() || !edit || IsWindowVisible(hwnd)) return 10;
    const std::filesystem::path folder(preview);
    std::ifstream input(folder / L"timing.tsv", std::ios::binary);
    if (!input) return 11;
    Output csv(folder / L"timing.csv");
    if (!csv.valid()) return 12;
    Output memory(folder / L"timing-memory.txt");
    if (!memory.valid() || !csv.write("key,ms,count\r\n")) return 13;

    // メッセージループを動かさずにワーカーの結果だけを受け取り、描画を計測から除く。
    const auto settle = [&]() {
        if (!pending || composing) return false;
        auto result = worker.take(120s);
        if (!result || result->revision != revision || result->state != State::complete) return false;
        const auto count = result->issues.size();
        accept(std::move(result));
        return !pending && !failed && !partial && issues.size() == count &&
            lines.size() == count && current == (count ? 0 : -1);
    };
    const auto discardReady = [&]() {
        MSG msg{};
        // take() で直接受け取った分の通知をキューに残さない。
        while (PeekMessageW(&msg, hwnd, Worker::ready, Worker::ready, PM_REMOVE)) {}
    };
    if (!settle() || snapshot.empty() || issues.empty()) return 14;
    discardReady();

    std::string row, key;
    std::wstring text;
    Clock::time_point finished{};
    size_t samples = 0;
    while (std::getline(input, row)) {
        std::string_view record(row);
        if (!samples && record.starts_with("\xef\xbb\xbf")) record.remove_prefix(3);
        if (!parse(record, key, profile, text)) return 15;

        // load() やプロファイル選択で先に校正が始まるのを防ぎ、F5 の経路だけを通す。
        internal = true;
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SendMessageW(edit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
        SendMessageW(edit, EM_SETSEL, 0, 0);
        SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
        internal = false;
        if (pending || read() != text) return 16;
        const auto previous = revision;
        const auto begin = Clock::now();
        SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(Check, 1), 0);
        if (!settle()) return 17;
        finished = Clock::now();
        if (revision != previous + 1 || snapshot != text || read() != text) return 18;
        discardReady();

        const auto ms = std::chrono::duration<double, std::milli>(finished - begin).count();
        std::ostringstream recordOut;
        recordOut.imbue(std::locale::classic());
        recordOut << key << ',' << std::fixed << std::setprecision(6) << ms << ',' << issues.size() << "\r\n";
        if (!recordOut || !csv.write(recordOut.str())) return 19;
        ++samples;
    }
    if (!samples || input.bad() || !input.eof() || !csv.flush()) return 20;

    // ワーカーは無操作 30 秒でモデルを解放する。最後の反映時刻を起点に待つ。
    std::this_thread::sleep_until(finished + 33500ms);
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, counters.cb)) return 21;
    if (!memory.write(std::to_string(counters.PeakWorkingSetSize) + " " +
                      std::to_string(counters.WorkingSetSize) + "\r\n") || !memory.flush()) return 22;
    csv.commit();
    memory.commit();
    return 0;
} catch (...) {
    return 23;
}
}
