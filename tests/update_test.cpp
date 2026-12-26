#include "update.h"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace bunritsu;
using namespace bunritsu::update_detail;
using std::wstring;
using std::wstring_view;
namespace fs = std::filesystem;

void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

const wstring digest = L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const wstring assetUrl =
    L"https://github.com/tsuyoshi-otake/bunritsu/releases/download/v1.10.0/bunritsu-1.10.0-setup-x64.exe";
const wstring asset = LR"({"name":"bunritsu-1.10.0-setup-x64.exe","state":"uploaded","size":3,"digest":"sha256:)"
    + digest + LR"(","browser_download_url":")" + assetUrl + L"\"}";
const wstring metadata = LR"({"tag_name":"v1.10.0","draft":false,"prerelease":false,"assets":[)"
    + asset + L"]}";

wstring replace(wstring_view from, wstring_view to) {
    auto value = metadata;
    value.replace(value.find(from), from.size(), to);
    return value;
}

void verifyMetadata() {
    UpdateRelease release;
    wstring error;
    for (const auto* current : {L"0.0.0", L"0.99.9", L"1.9.99", L"1.10.0", L"1.10.1", L"2.0.0"}) {
        expect(parseRelease(metadata, current, release, error) && error.empty(), "安定版の解析");
        const auto value = wstring_view(current);
        expect(release.available == (value.starts_with(L"0.") || value == L"1.9.99"), "数値による版の比較");
        if (release.available) {
            expect(release.size == 3 && release.url == assetUrl && release.sha256 == digest &&
                   release.version == L"1.10.0", "更新候補の内容");
        } else expect(release.url.empty(), "同一・古い版には実行候補を返さない");
    }

    auto invalid = [&](wstring_view data) {
        expect(!parseRelease(data, L"1.0.0", release, error) && !error.empty() &&
               !release.available && release.url.empty(), "不正なリリースの拒否と前回結果の破棄");
    };
    invalid(L"");
    invalid(L"{");
    invalid(L"{}");
    invalid(L"[]");
    invalid(replace(L"\"draft\":false", L"\"draft\":true"));
    invalid(replace(L"\"prerelease\":false", L"\"prerelease\":true"));
    invalid(replace(L"\"draft\":false,", L""));
    for (auto tag : {L"1.10.0", L"v01.10.0", L"V1.10.0", L"v1.10", L"v1.10.0.1", L"v1.10.0-rc1",
                     L"v1.10.0+build", L"v-1.10.0", L"v4294967296.0.0", L"v1.10.0/", L"v1.10.0 "})
        invalid(replace(L"v1.10.0", tag));
    for (auto version : {L"", L"1.2", L"v1.2.3", L"1..0", L"01.10.0", L"1.10.0 "})
        expect(!parseRelease(metadata, version, release, error), "不正な現在版");
    invalid(replace(asset, L""));
    invalid(replace(asset, asset + L"," + asset));
    invalid(replace(L"uploaded", L"starter"));
    invalid(replace(L"setup-x64.exe", L"setup-arm64.exe"));
    invalid(replace(L"setup-x64.exe", L"setup-x64.exe.zip"));
    invalid(replace(L"bunritsu-1.10.0", L"bunritsu-1.9.0"));
    invalid(replace(L"https://", L"http://"));
    invalid(replace(L"https://github.com", L"https://github.com.example.invalid"));
    invalid(replace(L"https://github.com", L"https://github.com@other.invalid"));
    invalid(replace(L"/tsuyoshi-otake/", L"/someone-else/"));
    invalid(replace(L"download/v1.10.0", L"download/v1.10.1"));
    invalid(replace(assetUrl, assetUrl + L"?redirect=1"));
    invalid(replace(L"sha256:", L"sha512:"));
    invalid(replace(digest, L"abcd"));
    invalid(replace(digest, wstring(64, L'g')));
    invalid(replace(L"\"sha256:" + digest + L"\"", L"null"));
    for (auto size : {L"0", L"-1", L"2.5", L"2147483649", L"null", L"\"3\""})
        invalid(replace(L"\"size\":3", wstring(L"\"size\":") + size));
    expect(parseRelease(replace(L"\"size\":3", L"\"size\":2147483648"), L"1.0.0", release, error),
           "サイズ上限");
    expect(parseRelease(replace(asset, L"{\"name\":\"source.zip\"}," + asset),
                        L"1.0.0", release, error) && release.available, "同梱の別資材は無視");
    UpdateFile file;
    expect(!downloadUpdate(release, file, error) && !file, "オフラインの記述だけでは起動不可");
    expect(!launchUpdate(file, error) && !error.empty(), "検証結果なしの起動拒否");

    std::stop_source stop;
    stop.request_stop();
    expect(!checkUpdate(L"0.0.0", release, error, stop.get_token()) &&
           !release.available && !error.empty(), "通信前の中止");
    expect(!downloadUpdate(release, file, error, stop.get_token()) && !file && !error.empty(),
           "取得前の中止");
}

void verifyRedirects() {
    const wstring host = L"https://release-assets.githubusercontent.com";
    const wstring path = L"/github-production-release-asset/123/012345ab-67cd?sig=123%2Fabc";
    expect(trustedRedirect(host + path), "GitHub の正規の転送先");
    expect(!trustedRedirect(L"http://release-assets.githubusercontent.com" + path), "平文の転送");
    expect(!trustedRedirect(host + L".invalid" + path), "ホスト名の前方一致");
    expect(!trustedRedirect(host + L"@example.org" + path), "利用者情報で偽装した URL");
    expect(!trustedRedirect(host + L":443" + path), "任意のポート");
    expect(!trustedRedirect(host + path + L"#part"), "フラグメント");
    expect(!trustedRedirect(host + path + L"\r\n"), "改行を含む URL");
    expect(!trustedRedirect(host + L"/github-production-release-asset/123/../42"), "相対要素");
    expect(!trustedRedirect(L"https://raw.githubusercontent.com" + path), "別の配布種別");
    expect(!trustedRedirect(L"/relative"), "相対 URL");
}

struct Temporary {
    fs::path path;
    Temporary() {
        wchar_t pathName[MAX_PATH]{};
        expect(GetTempFileNameW(fs::temp_directory_path().c_str(), L"brt", 0, pathName) != 0, "一時ファイル");
        path = pathName;
    }
    ~Temporary() { DeleteFileW(path.c_str()); }
    void write(std::string_view content) const {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.exceptions(std::ios::badbit | std::ios::failbit);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.close();
    }
};

void verifyContents() {
    Temporary data;
    UpdateRelease release;
    wstring error;
    expect(parseRelease(metadata, L"1.0.0", release, error), "検証用リリース");
    for (auto contents : {"", "ab", "abcd", "abd"}) {
        data.write(contents);
        expect(!verifyFile(data.path, release, error) && !error.empty(), "欠落・過大・同じサイズの改ざん");
    }
    data.write("abc");
    {
        auto lock = verifyFile(data.path, release, error);
        expect(lock && error.empty(), "正しいダイジェスト");
        HANDLE write = CreateFileW(data.path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (write != INVALID_HANDLE_VALUE) CloseHandle(write);
        expect(write == INVALID_HANDLE_VALUE && !DeleteFileW(data.path.c_str()), "検証後の書き換え・削除禁止");
    }
    std::stop_source stop;
    stop.request_stop();
    expect(!verifyFile(data.path, release, error, stop.get_token()), "検証中止");
    data.write("abc");
    expect(DeleteFileW(data.path.c_str()) && !verifyFile(data.path, release, error), "検証後の解放と欠落");
}

// 手動指定時のみ。通常の試験は一切通信せず、どの試験でも起動しない。
void printError(const wstring& error) {
    const auto size = static_cast<int>(error.size());
    const auto bytes = WideCharToMultiByte(CP_UTF8, 0, error.data(), size, nullptr, 0, nullptr, nullptr);
    std::string message(static_cast<size_t>(bytes), '\0');
    if (bytes && WideCharToMultiByte(CP_UTF8, 0, error.data(), size, message.data(), bytes, nullptr, nullptr))
        std::cerr << message << "\n";
}

void live(bool download) {
    UpdateRelease release;
    wstring error;
    if (!checkUpdate(L"0.0.0", release, error) || !release.available) {
        printError(error);
        throw std::runtime_error("GitHub からの更新確認");
    }
    std::wcout << release.version << L"  " << release.size << L" bytes\n";
    if (!download) return;
    UpdateFile package;
    auto changed = release;
    changed.url += L"#changed";
    expect(!downloadUpdate(changed, package, error) && !package, "確認済み URL の書き換え");
    std::stop_source source;
    source.request_stop();
    expect(!downloadUpdate(release, package, error, source.get_token()) && !package, "取得中止");
    if (!downloadUpdate(release, package, error) || !package) {
        printError(error);
        throw std::runtime_error("インストーラーの取得・ファイル検証");
    }
    package.reset();
}
}

int wmain(int argc, wchar_t** argv) {
    try {
        verifyMetadata();
        verifyRedirects();
        verifyContents();
        if (argc == 2 && wstring_view(argv[1]) == L"--live") live(true);
        else if (argc == 2 && wstring_view(argv[1]) == L"--live-check") live(false);
        else if (argc != 1) return 2;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
