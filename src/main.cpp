#include "window.h"
#include <commctrl.h>
#include <ole2.h>
#include <shellapi.h>
#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string_view>

namespace bunritsu {
namespace {
struct MenuEntry {
    int command;
    const wchar_t* caption;
};

bool addMenu(HMENU bar, const wchar_t* name, std::initializer_list<MenuEntry> entries) {
    HMENU popup = CreatePopupMenu();
    if (!popup) return false;
    for (const auto& entry : entries) {
        if (!AppendMenuW(popup, entry.command ? MF_STRING : MF_SEPARATOR,
                         entry.command, entry.caption)) {
            DestroyMenu(popup);
            return false;
        }
    }
    if (AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), name)) return true;
    DestroyMenu(popup);
    return false;
}
}

HMENU makeMenu() {
    HMENU bar = CreateMenu();
    if (!bar) return nullptr;
    constexpr MenuEntry separator{0, nullptr};
    if (addMenu(bar, L"ファイル(&F)", {
            {New, L"新規作成(&N)\tCtrl+N"},
            {Open, L"開く(&O)...\tCtrl+O"},
            {Save, L"名前を付けて保存(&S)...\tCtrl+S"},
            separator, {Example, L"サンプル原稿を開く(&M)"},
            separator, {Quit, L"終了(&X)\tAlt+F4"}
        }) &&
        addMenu(bar, L"編集(&E)", {
            {Undo, L"元に戻す(&U)\tCtrl+Z"}, {Redo, L"やり直す(&R)\tCtrl+Y"},
            separator, {Cut, L"切り取り(&T)\tCtrl+X"}, {Copy, L"コピー(&C)\tCtrl+C"},
            {Paste, L"貼り付け(&P)\tCtrl+V"}, {SelectAll, L"すべて選択(&A)\tCtrl+A"}
        }) &&
        addMenu(bar, L"校正(&P)", {
            {Check, L"校正を開始(&C)\tF5"},
            {Next, L"次の指摘(&N)\tF7"}, {Previous, L"前の指摘(&P)\tShift+F7"},
            {Apply, L"修正する(&A)\tCtrl+Enter"}, {Ignore, L"見送る(&I)\tCtrl+I"},
            {Candidate, L"次の候補(&V)\tCtrl+J"},
            separator, {General, profiles[0]}, {Official, profiles[1]}, {Technical, profiles[2]},
            {PublicRelations, profiles[3]}
        }) &&
        addMenu(bar, L"ヘルプ(&H)", {{Update, L"アップデートを確認(&U)"}, separator,
            {About, L"文律のバージョン情報(&A)"}})) return bar;
    DestroyMenu(bar);
    return nullptr;
}

HACCEL shortcuts() {
    constexpr BYTE ctrl = FVIRTKEY | FCONTROL;
    ACCEL keys[] = {
        {ctrl, 'N', New}, {ctrl, 'O', Open}, {ctrl, 'S', Save},
        {ctrl, 'Z', Undo}, {ctrl, 'Y', Redo}, {ctrl, 'X', Cut},
        {ctrl, 'C', Copy}, {ctrl, 'V', Paste}, {ctrl, 'A', SelectAll},
        {FVIRTKEY, VK_F5, Check}, {FVIRTKEY, VK_F7, Next},
        {FVIRTKEY | FSHIFT, VK_F7, Previous},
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
        !AdjustWindowRectExForDpi(&frame, style, TRUE, 0, dpi)) return 1;
    const LONG width = std::min(frame.right - frame.left, work.right - work.left);
    const LONG height = std::min(frame.bottom - frame.top, work.bottom - work.top);
    const int x = work.left + (work.right - work.left - width) / 2;
    const int y = work.top + (work.bottom - work.top - height) / 2;
    Window window;
    HMENU menu = makeMenu();
    if (!menu) return 1;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"文律", style, x, y, width, height,
                               nullptr, menu, instance, &window);
    if (!hwnd) {
        if (IsMenu(menu)) DestroyMenu(menu);
        return 1;
    }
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
