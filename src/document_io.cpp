#include "document_io.h"

#include <windows.h>
#include <memory>
#include <string_view>

namespace bunritsu {
namespace {

constexpr DWORD maxBytes = 4 * 1024 * 1024;
constexpr auto tooLarge = L"UTF-8で4 MiB以内の原稿を指定してください。";
constexpr auto notText = L"原稿に無効な文字またはNUL文字があります。";
constexpr auto notFile = L"リンクやフォルダーではなく、通常のファイルを指定してください。";
using File = std::unique_ptr<void, decltype(&CloseHandle)>;

bool fail(std::wstring& error, const wchar_t* message) {
    error = message;
    return false;
}

// Windowsの代替データストリームや、途中で切り詰められるパスを使わない。
bool validPath(const std::wstring& path) {
    const auto start = path.size() >= 2 && path[1] == L':' ? 2u : 0u;
    return !path.empty() && path.find(L'\0') == std::wstring::npos &&
           path.find(L':', start) == std::wstring::npos;
}

} // namespace

bool loadText(const std::wstring& path, std::wstring& text, std::wstring& error) {
    if (!validPath(path)) return fail(error, notFile);
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return fail(error, L"原稿を開けませんでした。");
    File file(handle, CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return fail(error, notFile);
    if (info.nFileSizeHigh || info.nFileSizeLow > maxBytes) return fail(error, tooLarge);

    std::string bytes(info.nFileSizeLow, '\0');
    DWORD read = 0;
    if (!ReadFile(handle, bytes.data(), info.nFileSizeLow, &read, nullptr) || read != info.nFileSizeLow)
        return fail(error, L"原稿を最後まで読み込めませんでした。");
    std::string_view utf8(bytes);
    if (utf8.starts_with("\xef\xbb\xbf")) utf8.remove_prefix(3);
    if (utf8.find('\0') != std::string_view::npos) return fail(error, notText);

    // UTF-8のバイト数はUTF-16のコード単位数以上なので、変換は一度で足りる。
    std::wstring result(utf8.size(), L'\0');
    if (!utf8.empty()) {
        const int size = static_cast<int>(utf8.size());
        const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), size, result.data(), size);
        if (!n) return fail(error, L"文字コードがUTF-8の原稿を指定してください。");
        result.resize(n);
    }
    text.swap(result);
    error.clear();
    return true;
}

bool saveText(const std::wstring& path, const std::wstring& text, std::wstring& error) {
    if (!validPath(path)) return fail(error, notFile);
    const DWORD attrs = GetFileAttributesW(path.c_str());
    const bool exists = attrs != INVALID_FILE_ATTRIBUTES;
    if (!exists && GetLastError() != ERROR_FILE_NOT_FOUND)
        return fail(error, L"保存先を確認できませんでした。");
    if (exists && (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return fail(error, notFile);
    if (text.size() > maxBytes) return fail(error, tooLarge);
    if (text.find(L'\0') != std::wstring::npos) return fail(error, notText);

    std::string bytes;
    if (!text.empty()) {
        const int size = static_cast<int>(text.size());
        const auto encode = [&](char* data, int capacity) {
            return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, data,
                                       capacity, nullptr, nullptr);
        };
        const int n = encode(nullptr, 0);
        if (!n) return fail(error, notText);
        if (n > static_cast<int>(maxBytes)) return fail(error, tooLarge);
        bytes.resize(n);
        if (encode(bytes.data(), n) != n) return fail(error, notText);
    }

    // CREATE_NEWで既存ファイルを一切開かず、書き込み中は保存先を変更しない。
    const auto temp = path + L".br-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                      std::to_wstring(GetTickCount64()) + L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return fail(error, L"保存先に一時ファイルを作成できませんでした。");
    DWORD written = 0;
    const bool complete = WriteFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                          written == bytes.size() && FlushFileBuffers(handle);
    const bool closed = CloseHandle(handle) != FALSE;
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (exists ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!complete || !closed || !MoveFileExW(temp.c_str(), path.c_str(), flags)) {
        DeleteFileW(temp.c_str());
        return fail(error, L"原稿を保存できませんでした。書き込み権限や使用状況を確認してください。");
    }
    error.clear();
    return true;
}

} // namespace bunritsu
