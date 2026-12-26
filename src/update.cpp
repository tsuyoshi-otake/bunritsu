#include "update.h"
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <shlobj.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Web.Http.Headers.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace bunritsu {
namespace {
namespace fs = std::filesystem;
namespace http = winrt::Windows::Web::Http;
namespace filters = http::Filters;
namespace streams = winrt::Windows::Storage::Streams;
using namespace std::chrono_literals;
using std::wstring;
using std::wstring_view;
using Clock = std::chrono::steady_clock;

constexpr auto metadataLimit = 2ull * 1024 * 1024;
constexpr auto packageLimit = 2ull * 1024 * 1024 * 1024;
constexpr wchar_t latest[] = L"https://api.github.com/repos/tsuyoshi-otake/bunritsu/releases/latest";
constexpr wchar_t repo[] = L"https://github.com/tsuyoshi-otake/bunritsu/releases/download/";
constexpr wchar_t folderPrefix[] = L"Bunritsu-Update-";
constexpr wchar_t cancelled[] = L"更新をキャンセルしました。";

struct Failure {
    const wchar_t* text;
};
void require(bool ok, const wchar_t* reason) {
    if (!ok) throw Failure{reason};
}
void checkStop(std::stop_token stop) {
    require(!stop.stop_requested(), cancelled);
}

template<class F>
bool attempt(std::wstring& error, const wchar_t* fallback, F body) {
    error.clear();
    try {
        body();
        return true;
    } catch (const Failure& f) {
        error = f.text;
    } catch (const winrt::hresult_canceled&) {
        error = cancelled;
    } catch (...) {
        error = fallback;
    }
    return false;
}

struct Apartment {
    Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
    ~Apartment() {
        // 手動確認の作業スレッドは毎回終了する。次回は新しいアパートメントの
        // ファクトリを取得し、終了した WinRT のキャッシュを再利用しない。
        winrt::clear_factory_cache();
        winrt::uninit_apartment();
    }
};
struct Close {
    void operator()(HANDLE handle) const noexcept { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, Close>;

using Version = std::array<std::uint32_t, 3>;
bool parseVersion(wstring_view value, Version& result) noexcept {
    for (size_t i = 0; i < result.size(); ++i) {
        const size_t end = value.find(L'.');
        const auto part = value.substr(0, end);
        if (part.empty() || part.size() > 10 || (part.size() > 1 && part.front() == L'0')) return false;
        std::uint64_t number{};
        for (const auto c : part) {
            if (c < L'0' || c > L'9') return false;
            number = number * 10 + (c - L'0');
        }
        if (number > (std::numeric_limits<std::uint32_t>::max)()) return false;
        result[i] = static_cast<std::uint32_t>(number);
        if (i + 1 == result.size()) return end == wstring_view::npos;
        if (end == wstring_view::npos) return false;
        value.remove_prefix(end + 1);
    }
    return false;
}

wstring setupName(const wstring& version) {
    return L"bunritsu-" + version + L"-setup-x64.exe";
}
wstring setupUrl(const wstring& version) {
    return wstring(repo) + L'v' + version + L'/' + setupName(version);
}
bool isHex(wchar_t c) noexcept {
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}
bool validDigest(wstring_view s) noexcept {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), isHex);
}

UpdateRelease parseMetadata(wstring_view json, wstring_view current) {
    Version installed{}, offered{};
    require(parseVersion(current, installed), L"現在のバージョン番号を確認できません。");
    require(!json.empty() && json.size() <= metadataLimit && json.find(L'\0') == wstring_view::npos,
            L"更新情報の長さが正しくありません。");
    using winrt::Windows::Data::Json::JsonObject;
    auto root = JsonObject::Parse(winrt::hstring(json));
    require(!root.GetNamedBoolean(L"draft") && !root.GetNamedBoolean(L"prerelease"),
            L"正式リリースではないため、更新できません。");
    const wstring tag(root.GetNamedString(L"tag_name"));
    require(tag.starts_with(L'v') && parseVersion(wstring_view(tag).substr(1), offered),
            L"公開版のバージョン番号が正しくありません。");
    UpdateRelease result;
    result.version = tag.substr(1);
    if (offered <= installed) return result;

    const auto expected = setupName(result.version);
    for (const auto& entry : root.GetNamedArray(L"assets")) {
        const auto asset = entry.GetObject();
        if (wstring_view(asset.GetNamedString(L"name")) != expected) continue;
        require(result.url.empty(), L"同じ名前の更新ファイルが複数あります。");
        require(asset.GetNamedString(L"state") == L"uploaded", L"更新ファイルの公開が完了していません。");
        result.url = wstring(asset.GetNamedString(L"browser_download_url"));
        require(result.url == setupUrl(result.version), L"更新ファイルの配布先が正規の URL と一致しません。");
        const double size = asset.GetNamedNumber(L"size");
        require(size >= 1 && size <= static_cast<double>(packageLimit)
                && static_cast<double>(static_cast<std::uint64_t>(size)) == size,
                L"更新ファイルのサイズが不正か、上限の 2 GiB を超えています。");
        result.size = static_cast<std::uint64_t>(size);
        const wstring digest(asset.GetNamedString(L"digest", L""));
        require(digest.starts_with(L"sha256:") && validDigest(wstring_view(digest).substr(7)),
                L"GitHub の SHA-256 検証値を確認できません。");
        result.sha256 = digest.substr(7);
        for (auto& c : result.sha256) if (c >= L'A' && c <= L'F') c += L'a' - L'A';
    }
    require(!result.url.empty(), L"このバージョンの Windows x64 インストーラーが見つかりません。");
    result.available = true;
    return result;
}

// 待機は通信専用スレッド上だけで行う。非同期処理に停止要求を直接伝え、
// 通信が進まない場合の期限と、低速転送を含む処理全体の期限を両方設ける。
template<class Async>
auto receive(Async const& operation, std::stop_token stop, Clock::time_point deadline) {
    using winrt::Windows::Foundation::AsyncStatus;
    const std::stop_callback cancel(stop, [operation]() noexcept {
        try { operation.Cancel(); } catch (...) { /* 完了と競合しても下の停止判定を通す。 */ }
    });
    const auto duration = std::min(Clock::duration(20s), deadline - Clock::now());
    if (duration <= Clock::duration::zero() ||
        operation.wait_for(std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(duration))
            == AsyncStatus::Started) {
        operation.Cancel();
        throw Failure{L"更新サーバーの応答が期限内に得られませんでした。"};
    }
    checkStop(stop);
    return operation.GetResults();
}

template<class Sink>
void fetch(const wstring& url, std::uint64_t expected, std::stop_token stop, Sink sink) {
    checkStop(stop);
    const bool metadata = expected == 0;
    const auto deadline = Clock::now() + (metadata ? 45s : 20min);
    filters::HttpBaseProtocolFilter filter;
    filter.AllowAutoRedirect(false);
    filter.AllowUI(false);
    filter.AutomaticDecompression(false);
    filter.CookieUsageBehavior(filters::HttpCookieUsageBehavior::NoCookies);
    filter.CacheControl().ReadBehavior(filters::HttpCacheReadBehavior::NoCache);
    filter.CacheControl().WriteBehavior(filters::HttpCacheWriteBehavior::NoCache);
    const http::HttpClient client(filter);
    wstring address = url;
    for (unsigned step = 0; step < 3; ++step) {
        checkStop(stop);
        http::HttpRequestMessage request(http::HttpMethod::Get(), winrt::Windows::Foundation::Uri(address));
        auto headers = request.Headers();
        require(headers.TryAppendWithoutValidation(L"User-Agent", L"Bunritsu-Updater/1.0"),
                L"更新要求を作成できません。");
        if (metadata) {
            headers.TryAppendWithoutValidation(L"Accept", L"application/vnd.github+json");
            headers.TryAppendWithoutValidation(L"X-GitHub-Api-Version", L"2022-11-28");
        }
        const auto response = receive(client.SendRequestAsync(request,
            http::HttpCompletionOption::ResponseHeadersRead), stop, deadline);
        const auto status = static_cast<int>(response.StatusCode());
        if (!metadata && (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
            // 任意の転送先や、別リポジトリのリリースへの誘導を認めない。
            address = wstring(response.Headers().Lookup(L"Location"));
            require(update_detail::trustedRedirect(address), L"許可されていないダウンロード先です。");
            continue;
        }
        require(status != 429 && status != 403, L"GitHub へのアクセスが制限されています。時間を置いて確認してください。");
        require(status != 404, L"GitHub で公開中の更新情報またはインストーラーが見つかりません。");
        require(status == 200, L"GitHub から更新情報またはファイルを取得できませんでした。");
        const auto content = response.Content();
        if (auto length = content.Headers().ContentLength()) {
            require(metadata ? length.Value() <= metadataLimit : length.Value() == expected,
                    L"受信するデータのサイズが正しくありません。");
        }
        const auto stream = receive(content.ReadAsInputStreamAsync(), stop, deadline);
        const streams::Buffer buffer(128 * 1024);
        std::uint64_t total{};
        const auto limit = metadata ? metadataLimit : expected;
        for (;;) {
            checkStop(stop);
            auto bytes = receive(stream.ReadAsync(buffer, buffer.Capacity(),
                streams::InputStreamOptions::Partial), stop, deadline);
            if (!bytes.Length()) break;
            total += bytes.Length();
            require(total <= limit, L"受信データが指定された大きさを超えました。");
            sink(std::span<const std::uint8_t>(bytes.data(), bytes.Length()));
        }
        require(metadata ? total != 0 : total == expected, L"更新データを最後まで受信できませんでした。");
        return;
    }
    throw Failure{L"更新ファイルの転送回数が上限を超えました。"};
}

class Digest {
    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_HASH_HANDLE hash{};
public:
    Digest() = default;
    Digest(const Digest&) = delete;
    Digest& operator=(const Digest&) = delete;
    ~Digest() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    wstring read(HANDLE file, std::uint64_t size, std::stop_token stop) {
        constexpr auto failure = L"SHA-256 を計算できませんでした。";
        require(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
                BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0, failure);
        std::vector<UCHAR> data(128 * 1024);
        for (;;) {
            checkStop(stop);
            DWORD count{};
            require(ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &count, nullptr) &&
                    count <= size, L"保存した更新ファイルを読み取れません。");
            if (!count) break;
            require(BCryptHashData(hash, data.data(), count, 0) >= 0, failure);
            size -= count;
        }
        require(size == 0, L"保存後の更新ファイルのサイズが一致しません。");
        std::array<UCHAR, 32> bytes{};
        require(BCryptFinishHash(hash, bytes.data(), static_cast<ULONG>(bytes.size()), 0) >= 0, failure);
        constexpr wchar_t digits[] = L"0123456789abcdef";
        wstring hex;
        for (const auto b : bytes) {
            hex += digits[b >> 4];
            hex += digits[b & 15];
        }
        return hex;
    }
};

fs::path localData() {
    PWSTR raw{};
    require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw)),
            L"ユーザーの保存先を取得できません。");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> memory(raw, CoTaskMemFree);
    fs::path root(raw);
    require(root.is_absolute() && root.native().size() >= 3 && root.native()[1] == L':' &&
            GetDriveTypeW(root.root_path().c_str()) == DRIVE_FIXED,
            L"更新ファイルはローカルのユーザーフォルダーにのみ保存できます。");
    return root;
}

Handle lockFolder(const fs::path& path) {
    HANDLE raw = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return {};
    Handle dir(raw);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(raw, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return dir;
}

// 既存の一時フォルダーは再利用せず、現在のユーザーだけがアクセスできる
// 保護された DACL を作成時に設定する。子のファイルにも同じ権限を継承する。
void makePrivateDirectory(const fs::path& path) {
    constexpr auto reason = L"更新専用のフォルダーを作成できません。";
    HANDLE token{};
    require(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) != FALSE, reason);
    Handle ownerToken(token);
    DWORD bytes{};
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    require(bytes != 0, reason);
    std::vector<BYTE> info(bytes);
    require(GetTokenInformation(token, TokenUser, info.data(), bytes, &bytes) != FALSE, reason);
    PWSTR sid{};
    require(ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(info.data())->User.Sid,
                                  &sid) != FALSE, reason);
    std::unique_ptr<void, decltype(&LocalFree)> sidMemory(sid, LocalFree);
    const auto descriptor = wstring(L"D:P(A;OICI;FA;;;") + sid + L")";
    PSECURITY_DESCRIPTOR acl{};
    require(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        descriptor.c_str(), SDDL_REVISION_1, &acl, nullptr) != FALSE, reason);
    std::unique_ptr<void, decltype(&LocalFree)> aclMemory(acl, LocalFree);
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), acl, FALSE};
    require(CreateDirectoryW(path.c_str(), &security) != FALSE, reason);
}

wstring randomFolder() {
    GUID id{};
    wchar_t suffix[39]{};
    require(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id, suffix, 39) == 39,
            L"保存先の識別子を生成できません。");
    return wstring(folderPrefix) + suffix;
}
bool isUpdateDirectory(wstring_view name) {
    if (!name.starts_with(folderPrefix)) return false;
    name.remove_prefix(std::size(folderPrefix) - 1);
    if (name.size() != 38 || name.front() != L'{' || name.back() != L'}') return false;
    for (size_t i = 1; i < 37; ++i) {
        const bool separator = i == 9 || i == 14 || i == 19 || i == 24;
        if (separator ? name[i] != L'-' : !isHex(name[i])) return false;
    }
    return true;
}
bool isSetupName(wstring_view name) {
    constexpr wstring_view start = L"bunritsu-", end = L"-setup-x64.exe";
    if (!name.starts_with(start) || !name.ends_with(end) || name.size() <= start.size() + end.size())
        return false;
    Version version{};
    return parseVersion(name.substr(start.size(), name.size() - start.size() - end.size()), version);
}

template<class Visit>
void enumerate(const fs::path& mask, Visit visit) {
    WIN32_FIND_DATAW data{};
    HANDLE raw = FindFirstFileW(mask.c_str(), &data);
    if (raw == INVALID_HANDLE_VALUE) return;
    const std::unique_ptr<void, decltype(&FindClose)> search(raw, FindClose);
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            visit(wstring_view(data.cFileName), data.dwFileAttributes);
    } while (FindNextFileW(raw, &data));
}
} // namespace

namespace update_detail {
bool parseRelease(wstring_view json, wstring_view current, UpdateRelease& release, wstring& error) {
    release = {};
    return attempt(error, L"GitHub の更新情報を解析できません。", [&] {
        Apartment apartment;
        release = parseMetadata(json, current);
    });
}

bool trustedRedirect(wstring_view url) {
    // GitHub Releases が返す一時署名付き URL。ホスト名の部分一致を許可しない。
    if (url.size() > 16384 || url.find_first_of(L"#\\") != wstring_view::npos ||
        std::any_of(url.begin(), url.end(), [](wchar_t c) { return c < 33 || c > 126; })) return false;
    for (const wstring_view prefix : {
            L"https://release-assets.githubusercontent.com/github-production-release-asset/",
            L"https://objects.githubusercontent.com/github-production-release-asset-2e65be/"}) {
        if (!url.starts_with(prefix)) continue;
        const auto path = url.substr(prefix.size(), url.find(L'?') - prefix.size());
        const auto slash = path.find(L'/');
        if (!slash || slash == wstring_view::npos || slash + 1 == path.size()) return false;
        return path.substr(0, slash).find_first_not_of(L"0123456789") == wstring_view::npos
            && path.substr(slash + 1).find_first_not_of(L"0123456789abcdefABCDEF-") == wstring_view::npos;
    }
    return false;
}

struct ReadLock {
    Handle handle;
    explicit ReadLock(HANDLE file) : handle(file) {}
};
std::shared_ptr<const ReadLock> verifyFile(const fs::path& path,
        const UpdateRelease& release, wstring& error, std::stop_token stop) {
    std::shared_ptr<const ReadLock> result;
    attempt(error, L"更新ファイルの検証に失敗しました。", [&] {
        checkStop(stop);
        require(release.size && release.size <= packageLimit && validDigest(release.sha256),
                L"更新ファイルの検証情報が不正です。");
        // 書き込みと削除を共有しない同一ハンドルで読み取り、起動完了まで保持する。
        HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        require(raw != INVALID_HANDLE_VALUE, L"更新ファイルを排他的に確認できません。");
        Handle guard(raw);
        BY_HANDLE_FILE_INFORMATION info{};
        LARGE_INTEGER size{};
        require(GetFileInformationByHandle(raw, &info) && info.nNumberOfLinks == 1 &&
                !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
                GetFileSizeEx(raw, &size) && size.QuadPart == static_cast<LONGLONG>(release.size),
                L"保存後のファイルの種類またはサイズが一致しません。");
        require(Digest{}.read(raw, release.size, stop) == release.sha256,
                L"SHA-256 が一致しません。安全のため更新ファイルは実行しません。");
        checkStop(stop);
        result = std::make_shared<ReadLock>(raw);
        guard.release();
    });
    return result;
}
} // namespace update_detail

struct UpdatePackage {
    fs::path folder;
    fs::path path;
    Handle directory;
    std::shared_ptr<const update_detail::ReadLock> verified;
    bool created{};
    mutable std::atomic_bool started{};
    ~UpdatePackage() {
        if (!created || started.load()) return;
        verified.reset();
        if (directory && !path.empty()) DeleteFileW(path.c_str());
        directory.reset();
        RemoveDirectoryW(folder.c_str());
    }
};

bool checkUpdate(wstring_view current, UpdateRelease& release, wstring& error, std::stop_token stop) {
    release = {};
    return attempt(error, L"GitHub に接続できません。接続状況と公開情報を確認してください。", [&] {
        checkStop(stop);
        Version version{};
        require(parseVersion(current, version), L"現在のバージョン番号が不正です。");
        Apartment apartment;
        std::string bytes;
        fetch(latest, 0, stop, [&](std::span<const std::uint8_t> part) {
            bytes.append(reinterpret_cast<const char*>(part.data()), part.size());
        });
        checkStop(stop);
        const auto length = static_cast<int>(bytes.size());
        int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, nullptr, 0);
        wstring json(static_cast<size_t>(chars), L'\0');
        require(chars && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length,
            json.data(), chars) == chars, L"更新情報が正しい UTF-8 形式ではありません。");
        auto parsed = parseMetadata(json, current);
        if (parsed.available) parsed.confirmed = std::make_shared<const UpdateRelease>(parsed);
        checkStop(stop);
        release = std::move(parsed);
    });
}

bool downloadUpdate(const UpdateRelease& release, UpdateFile& file, wstring& error, std::stop_token stop) {
    file.reset();
    return attempt(error, L"更新ファイルをダウンロードできませんでした。接続と空き容量を確認してください。", [&] {
        checkStop(stop);
        const auto& original = release.confirmed;
        require(original && release.available && release.url == original->url &&
                release.version == original->version && release.sha256 == original->sha256 &&
                release.size == original->size, L"更新情報が変更されています。更新を再確認してください。");
        Apartment apartment;
        auto package = std::make_shared<UpdatePackage>();
        package->folder = localData() / randomFolder();
        package->path = package->folder / setupName(release.version);
        makePrivateDirectory(package->folder);
        package->created = true;
        package->directory = lockFolder(package->folder);
        require(package->directory != nullptr, L"更新用フォルダーを保護できません。");
        HANDLE raw = CreateFileW(package->path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        require(raw != INVALID_HANDLE_VALUE, L"更新ファイルの保存先を作成できません。");
        Handle writer(raw);
        fetch(release.url, release.size, stop, [&](std::span<const std::uint8_t> bytes) {
            DWORD written{};
            require(WriteFile(raw, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
                    && written == bytes.size(), L"更新ファイルを保存できません。空き容量を確認してください。");
        });
        require(FlushFileBuffers(raw) != FALSE, L"更新ファイルをディスクに保存できません。");
        writer.reset();
        wstring failure;
        package->verified = update_detail::verifyFile(package->path, release, failure, stop);
        if (!package->verified) {
            error = std::move(failure);
            return;
        }
        checkStop(stop);
        file = std::move(package);
    }) && file != nullptr;
}

bool launchUpdate(const UpdateFile& file, wstring& error) {
    return attempt(error, L"インストーラーを起動できませんでした。", [&] {
        require(file && file->verified && file->directory, L"検証済みの更新ファイルがありません。");
        wstring command = L"\"" + file->path.native() + L"\" /CLOSEAPPLICATIONS";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        require(!file->started.exchange(true), L"インストーラーは既に起動しています。");
        // シェルや PATH の探索を介さず、検証済みの絶対パスを明示する。無人実行はしない。
        if (!CreateProcessW(file->path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            file->folder.c_str(), &startup, &process)) {
            file->started.store(false);
            throw Failure{L"インストーラーを起動できません。更新ファイルの実行が許可されているか確認してください。"};
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    });
}

void cleanupUpdates() noexcept {
    try {
        const auto root = localData();
        enumerate(root / L"Bunritsu-Update-{*}", [&](wstring_view name, DWORD attributes) {
            if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || !isUpdateDirectory(name)) return;
            const auto folder = root / name;
            auto lock = lockFolder(folder);
            if (!lock) return;
            enumerate(folder / L"bunritsu-*-setup-x64.exe", [&](wstring_view child, DWORD flags) {
                if (!(flags & FILE_ATTRIBUTE_DIRECTORY) && isSetupName(child))
                    DeleteFileW((folder / child).c_str());
            });
            lock.reset();
            RemoveDirectoryW(folder.c_str());
        });
    } catch (...) {
        // まだロック中のファイルや一時的な取得失敗は、次の起動時に再試行する。
    }
}
} // namespace bunritsu
