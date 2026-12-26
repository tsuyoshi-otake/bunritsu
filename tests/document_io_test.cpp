#include "../src/document_io.h"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using bunritsu::loadText;
using bunritsu::saveText;

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void writeBytes(const fs::path& path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file << bytes;
    file.close();
}

std::string readBytes(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(file.is_open(), "保存先の内容を確認できません");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void exercise(const fs::path& dir) {
    const fs::path file = dir / L"日本語 原稿.txt";
    const auto& path = file.native();
    std::wstring text = L"編集中";
    std::wstring error;
    check(!loadText(path, text, error) && text == L"編集中" && !error.empty(), "存在しない原稿");
    check(saveText(path, L"", error) && error.empty(), "空の原稿を新規保存");
    check(loadText(path, text, error) && text.empty(), "空の原稿の読み込み");
    writeBytes(file, "\xef\xbb\xbf");
    check(loadText(path, text, error) && text.empty(), "BOMのみの原稿");

    const std::string bytes = "文律\r\n😀校正\n末尾\r";
    const std::wstring original = L"文律\r\n😀校正\n末尾\r";
    writeBytes(file, "\xef\xbb\xbf" + bytes);
    check(loadText(path, text, error) && text == original, "BOMの除去と改行・絵文字の維持");
    check(saveText(path, text, error) && readBytes(file) == bytes, "BOMなしで置き換え");
    check(loadText(path, text, error) && text == original, "BOMなしの原稿");

    constexpr size_t limit = 4 * 1024 * 1024;
    for (const auto& invalid : {std::string("x\0y", 3), std::string("\xc0\x80"), std::string(limit + 1, 'x')}) {
        writeBytes(file, invalid);
        check(!loadText(path, text, error) && !error.empty() && text == original, "読込失敗時の原稿保持");
    }
    check(saveText(path, std::wstring(limit, L'x'), error), "上限ちょうどの保存");
    check(loadText(path, text, error) && text.size() == limit, "上限ちょうどの読み込み");
    writeBytes(file, bytes);
    for (const auto& invalid : {std::wstring(L"x\0y", 3), std::wstring(1, 0xd800), std::wstring(limit / 3 + 1, L'文')}) {
        check(!saveText(path, invalid, error) && !error.empty() && readBytes(file) == bytes,
              "保存失敗時の原本保持");
    }
    check(!saveText(dir.native(), L"x", error), "フォルダーへの書き込みを拒否");
    check(!saveText(path + L":data", L"x", error), "別ストリームへの書き込みを拒否");
    HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "排他ロックを取得できません");
    const bool saved = saveText(path, L"上書き", error);
    CloseHandle(lock);
    check(!saved && !error.empty() && readBytes(file) == bytes, "ロック中の原本保持");
    check(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1, "一時ファイルの消し忘れ");
}

} // namespace

int main() {
    const auto dir = fs::temp_directory_path() / (L"bunritsu-io-" + std::to_wstring(GetCurrentProcessId()) +
                                                  L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir)) return 1;
    int status = 0;
    try {
        exercise(dir);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        status = 1;
    }
    for (const auto& entry : fs::directory_iterator(dir)) fs::remove(entry.path());
    fs::remove(dir);
    return status;
}
