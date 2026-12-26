#pragma once
#include <windows.h>
#include <richedit.h>
#include "worker.h"
#include "update.h"
#include "report.h"
#include <array>
#include <future>

namespace bunritsu {
enum Action : int {
    New = 100, Open, Save, Quit, Undo, Redo, Cut, Copy, Paste, SelectAll, Check,
    Previous, Next, Apply, Ignore, Profile, General, Official, Technical, PublicRelations, Candidate, Example,
    About, Edit, Update, More, CopyManuscript, CopyFindings, CopySelected, CopyOptions,
    ZoomSmall, ZoomNormal, ZoomLarge, FirstResult = 500
};

inline constexpr int manuscriptZoom[] = {90, 100, 120};

inline constexpr const wchar_t* profiles[] = { L"一般文", L"告示・通知", L"技術文書", L"解説・広報" };
inline constexpr const wchar_t* categories[] = {
    L"", L"誤字・脱字", L"重複", L"敬語", L"用字・用語", L"表記ゆれ"
};

struct Layout {
    RECT toolbar, paper, editor, results, list, detail, status;
    int rowHeight, rows;
};
struct Button {
    RECT rect;
    int command;
    bool enabled;
};

class Window {
public:
    HWND hwnd = nullptr;
    static LRESULT CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM);
    int test(const std::wstring& preview);
private:
    HWND edit = nullptr;
    HICON icon = nullptr;
    int dpi = 96;
    int px(int units) const { return MulDiv(units, dpi, 96); }
    Layout box{};
    std::vector<Button> buttons;
    int hovered = 0, pressed = 0;
    int current = -1, top = 0;
    uint32_t profile = 0;
    bool internal = false, dirty = false, pending = false, failed = false;
    bool composing = false;
    bool partial = false;
    uint64_t revision = 0;
    Worker worker;
    // 更新結果は処理終了後に UI スレッドだけが受け取る。ワーカーは原稿やウィンドウを参照しない。
    struct UpdateResult {
        UpdateRelease release;
        UpdateFile file;
        std::wstring error;
    };
    std::future<UpdateResult> updateJob;
    std::stop_source stopUpdate;
    bool downloading = false;
    static constexpr UINT_PTR updateTimer = 2;
    void beginUpdate(UpdateRelease release = {});
    void receiveUpdate();
    std::wstring filename, snapshot;
    std::vector<Issue> issues;
    size_t characters = 0;
    int paragraphs = 0;
    std::vector<int> lines;
    static constexpr UINT_PTR copyTimer = 3;
    const wchar_t* copyNotice = nullptr;
    bool canExport() const { return !pending && !failed && !composing && !issues.empty(); }
    void exportReport(ReportScope scope);
    void showMenu(int command);
    struct Skipped { long start; std::wstring code, reason; };
    std::vector<Skipped> ignored;
    std::wstring newline = L"\r\n";
    bool currentValid() const { return !pending && current >= 0 && current < int(issues.size()); }
    void layout();
    void paint(HDC);
    int hit(POINT p) const;
    void title();
    void createEditor();
    static LRESULT CALLBACK editorMessages(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void load(std::wstring text, std::wstring name);
    void open();
    bool save();
    void savedAs(std::wstring name);
    bool confirm();
    void changed();
    void check(long from = 0, bool reveal = true, bool keepIgnored = false);
    void accept(std::optional<Result> result);
    void mark(bool reveal);
    void select(int index, bool reveal = true);
    void apply(bool ignore);
    void run(int command);
    void pickAtCaret();
    std::wstring read() const;
    LRESULT handle(UINT, WPARAM, LPARAM);
};
HACCEL shortcuts();
}
