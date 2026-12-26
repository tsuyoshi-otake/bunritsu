#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>

namespace bunritsu {

struct UpdatePackage;
using UpdateFile = std::shared_ptr<const UpdatePackage>;

struct UpdateRelease {
    std::wstring version;
    std::wstring url;
    std::wstring sha256;
    std::uint64_t size{};
    bool available{};

private:
    // 表示用の各項目が確認後に変更された場合はダウンロードを認めない。
    std::shared_ptr<const UpdateRelease> confirmed;
    friend bool checkUpdate(std::wstring_view, UpdateRelease&, std::wstring&, std::stop_token);
    friend bool downloadUpdate(const UpdateRelease&, UpdateFile&, std::wstring&, std::stop_token);
};

// 通信は UI 以外のスレッドから手動で呼ぶ。失敗時は出力を空にして理由を返す。
// current は現在の X.Y.Z。成功時も available が偽ならインストールはできない。
bool checkUpdate(std::wstring_view current, UpdateRelease& release, std::wstring& error,
                 std::stop_token stop = {});
bool downloadUpdate(const UpdateRelease& release, UpdateFile& file, std::wstring& error,
                    std::stop_token stop = {});

// 未保存の変更の扱いが決まってから、終了直前に一度だけ呼ぶ。更新は対話式。
// 起動前に最後の UpdateFile を解放した場合は、ダウンロードを破棄する。
bool launchUpdate(const UpdateFile& file, std::wstring& error);

// 次の通常起動で終了済みの更新ファイルを回収する。通信は行わない。
void cleanupUpdates() noexcept;

// 外部データを検証する境界。これらだけで起動可能な UpdateFile は生成できない。
namespace update_detail {
bool parseRelease(std::wstring_view json, std::wstring_view current, UpdateRelease& release,
                  std::wstring& error);
bool trustedRedirect(std::wstring_view url);
struct ReadLock;
std::shared_ptr<const ReadLock> verifyFile(const std::filesystem::path& path,
    const UpdateRelease& release, std::wstring& error, std::stop_token stop = {});
}
} // namespace bunritsu
