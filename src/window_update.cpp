#include "window.h"
#include <utility>

namespace bunritsu {
namespace {
constexpr auto caption = L"文律のアップデート";
void warn(HWND window, const std::wstring& text) {
    MessageBoxW(window, text.c_str(), caption, MB_ICONWARNING | MB_OK);
}
}

void Window::beginUpdate(UpdateRelease release) {
    if (updateJob.valid()) return;
    if (!SetTimer(hwnd, updateTimer, 160, nullptr)) {
        warn(hwnd,L"アップデートの確認を開始できませんでした。");
        return;
    }
    try {
        downloading = release.available;
        const auto token = stopUpdate.get_token();
        updateJob = std::async(std::launch::async, [token,release=std::move(release)]() mutable {
            UpdateResult reply;
            reply.release = std::move(release);
            const bool ok = reply.release.available
                ? downloadUpdate(reply.release,reply.file,reply.error,token)
                : checkUpdate(BUNRITSU_VERSION,reply.release,reply.error,token);
            if (!ok && reply.error.empty()) reply.error=L"更新の処理に失敗しました。";
            return reply;
        });
        InvalidateRect(hwnd,&box.toolbar,FALSE);
    } catch (...) {
        KillTimer(hwnd,updateTimer);
        warn(hwnd,L"アップデートの処理を開始できませんでした。");
    }
}

void Window::receiveUpdate() {
    if (!updateJob.valid() || updateJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    KillTimer(hwnd,updateTimer);
    InvalidateRect(hwnd,&box.toolbar,FALSE);
    try {
        auto reply = updateJob.get();
        if (!reply.error.empty()) {
            warn(hwnd,reply.error);
            return;
        }
        if (!downloading) {
            if (!reply.release.available) {
                MessageBoxW(hwnd,L"文律 " BUNRITSU_VERSION L" を使用中です。新しい安定版はありません。",
                    caption,MB_ICONINFORMATION | MB_OK);
                return;
            }
            auto prompt = std::wstring(L"文律 " BUNRITSU_VERSION L" から ") + reply.release.version +
                L" に更新できます。\n\nGitHub からインストーラー（約 " +
                std::to_wstring((reply.release.size + 1048575) / 1048576) +
                L" MiB）をダウンロードしますか？\n完了後に、原稿を保存してから更新できます。";
            if (MessageBoxW(hwnd,prompt.c_str(),caption,MB_ICONQUESTION | MB_YESNO) == IDYES)
                beginUpdate(std::move(reply.release));
            return;
        }
        if (!reply.file) {
            warn(hwnd,L"インストーラーを取得できませんでした。");
            return;
        }
        const auto prompt = dirty
            ? L"編集中の原稿を保存し、文律を終了してインストーラーを起動しますか？\n保存を中止した場合は更新しません。"
            : L"文律を終了してインストーラーを起動しますか？";
        if (MessageBoxW(hwnd,prompt,caption,MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return;
        if (dirty && !save()) return;
        if (!launchUpdate(reply.file,reply.error)) {
            warn(hwnd,reply.error.empty() ? L"インストーラーを起動できませんでした。" : reply.error);
            return;
        }
        DestroyWindow(hwnd);
    } catch (...) {
        warn(hwnd,L"アップデートを完了できませんでした。原稿を開いたままにします。");
    }
}
}
