#include "window.h"
#include <commctrl.h>
#include <ole2.h>
#include <shellapi.h>
#include <algorithm>
#include <iterator>
#include <string_view>

namespace bunritsu {
// メニューは対応するボタンを基準に開く。ツールバーの幅が変わっても位置を共有する。
void Window::showMenu(int command) {
    auto anchor = std::find_if(buttons.begin(),buttons.end(),[&](const Button& b) {
        return b.command == command && b.enabled;
    });
    if (anchor == buttons.end()) return;
    const bool right = command != Profile;
    POINT pt{right ? anchor->rect.right : anchor->rect.left, anchor->rect.bottom + px(4)};
    if (!ClientToScreen(hwnd,&pt)) return;

    auto menu = CreatePopupMenu();
    if (!menu) return;
    const auto add = [&](int id, const wchar_t* name, bool enabled = true) {
        AppendMenuW(menu,enabled ? MF_STRING : MF_GRAYED,id,name);
    };
    const auto separate = [&] { AppendMenuW(menu,MF_SEPARATOR,0,nullptr); };
    if (command == Profile) {
        for (int i = 0; i < int(std::size(profiles)); ++i) add(General + i,profiles[i]);
        CheckMenuRadioItem(menu,General,PublicRelations,General + profile,MF_BYCOMMAND);
    } else if (command == CopyOptions) {
        add(CopyManuscript,L"原稿と指摘をコピー(&C)\tCtrl+Shift+C",canExport());
        add(CopyFindings,L"指摘一覧のみコピー(&L)",canExport());
        add(CopySelected,L"選択中の指摘をコピー(&S)",canExport() && currentValid());
    } else {
        add(Example,L"サンプル原稿を開く(&M)");
        add(Check,L"原稿全体を再校正(&R)\tF5");
        add(CopyOptions,L"コピーする内容を選ぶ(&C)…",canExport());
        if (HMENU zoom = CreatePopupMenu()) {
            int numerator{}, denominator{};
            SendMessageW(edit,EM_GETZOOM,WPARAM(&numerator),LPARAM(&denominator));
            const auto percent = denominator ? MulDiv(numerator,100,denominator) : 100;
            for (int i=0; i<int(std::size(manuscriptZoom)); ++i) {
                const auto value = manuscriptZoom[i];
                auto label = std::to_wstring(value) + L"%";
                if (value==100) label += L"（標準）";
                AppendMenuW(zoom,MF_STRING,ZoomSmall+i,label.c_str());
                if (value==percent) CheckMenuItem(zoom,ZoomSmall+i,MF_BYCOMMAND | MF_CHECKED);
            }
            if (!AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(zoom),L"本文の表示倍率(&Z)"))
                DestroyMenu(zoom);
        }
        separate();
        add(Redo,L"やり直す(&Y)\tCtrl+Y", SendMessageW(edit,EM_CANREDO,0,0)!=0);
        CHARRANGE range{};
        SendMessageW(edit,EM_EXGETSEL,0,LPARAM(&range));
        add(Cut,L"切り取り(&T)\tCtrl+X",range.cpMin!=range.cpMax);
        add(Copy,L"コピー(&O)\tCtrl+C",range.cpMin!=range.cpMax);
        add(Paste,L"貼り付け(&P)\tCtrl+V",IsClipboardFormatAvailable(CF_UNICODETEXT)!=FALSE);
        add(SelectAll,L"すべて選択(&A)\tCtrl+A");
        separate();
        add(Update,L"アップデートを確認(&U)",!updateJob.valid());
        add(About,L"文律のバージョン情報(&B)");
        add(Quit,L"終了(&X)\tAlt+F4");
    }
    const int selected = TrackPopupMenu(menu,TPM_RETURNCMD | TPM_NONOTIFY |
        (right ? TPM_RIGHTALIGN : TPM_LEFTALIGN),pt.x,pt.y,0,hwnd,nullptr);
    DestroyMenu(menu);
    if (selected) run(selected);
}

HACCEL shortcuts() {
    constexpr BYTE ctrl = FVIRTKEY | FCONTROL;
    ACCEL keys[] = {
        {ctrl, 'N', New}, {ctrl, 'O', Open}, {ctrl, 'S', Save},
        {ctrl, 'Z', Undo}, {ctrl, 'Y', Redo}, {ctrl, 'X', Cut},
        {ctrl, 'C', Copy}, {ctrl, 'V', Paste}, {ctrl, 'A', SelectAll},
        {FVIRTKEY, VK_F5, Check}, {FVIRTKEY, VK_F7, Next},
        {FVIRTKEY | FSHIFT, VK_F7, Previous},
        {FVIRTKEY, VK_F10, More}, {FVIRTKEY | FALT, 'P', Profile},
        {ctrl | FSHIFT, 'C', CopyManuscript},
        {ctrl, VK_RETURN, Apply}, {ctrl, 'I', Ignore}, {ctrl, 'J', Candidate}
    };
    return CreateAcceleratorTableW(keys, static_cast<int>(std::size(keys)));
}

namespace {
int run(HINSTANCE instance, int show, bool selfTest, const std::wstring& preview) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpszClassName = L"Bunritsu.DocumentWindow";
    wc.lpfnWndProc = Window::dispatch;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    if (!RegisterClassExW(&wc)) return 1;

    constexpr DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    const UINT dpi = GetDpiForSystem();
    RECT work{}, frame{0, 0, MulDiv(1220, dpi, 96), MulDiv(770, dpi, 96)};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) ||
        !AdjustWindowRectExForDpi(&frame, style, FALSE, 0, dpi)) return 1;
    const LONG width = std::min(frame.right - frame.left, work.right - work.left);
    const LONG height = std::min(frame.bottom - frame.top, work.bottom - work.top);
    const int x = work.left + (work.right - work.left - width) / 2;
    const int y = work.top + (work.bottom - work.top - height) / 2;
    Window window;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"文律", style, x, y, width, height,
                               nullptr, nullptr, instance, &window);
    if (!hwnd) return 1;
    if (selfTest) {
        const int result = window.test(preview);
        DestroyWindow(hwnd);
        return result;
    }
    cleanupUpdates();
    HACCEL keys = shortcuts();
    if (!keys) {
        DestroyWindow(hwnd);
        return 1;
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    MSG msg{};
    BOOL status;
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (!TranslateAcceleratorW(hwnd, keys, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    DestroyAcceleratorTable(keys);
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    return status < 0 ? 1 : static_cast<int>(msg.wParam);
}
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return 1;
    const bool selfTest = count >= 2 && std::wstring_view(args[1]) == L"--self-test";
    const std::wstring preview = selfTest && count >= 3 ? args[2] : L"";
    LocalFree(args);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
    if (!InitCommonControlsEx(&controls) || FAILED(OleInitialize(nullptr))) return 1;
    HMODULE richEdit = LoadLibraryExW(L"msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    int result = richEdit ? bunritsu::run(instance, show, selfTest, preview) : 1;
    if (richEdit) FreeLibrary(richEdit);
    OleUninitialize();
    if (!selfTest && result != 0) {
        MessageBoxW(nullptr, L"文律の画面を起動できませんでした。", L"文律", MB_ICONERROR);
    }
    return result;
}
