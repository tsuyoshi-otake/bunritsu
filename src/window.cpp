#include "window.h"
#include "document_io.h"
#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>
#include <ole2.h>
#include <richole.h>
#include <tom.h>
#include <algorithm>
#include <filesystem>
#include <set>
#include <tuple>

namespace bunritsu {
namespace {
constexpr auto sample =
    L"体験会の開催に向けて\r\r"
    L"企画チームの皆さま\r\r"
    L"先日お送りいただいた企画書を拝見させていただきました。"
    L"初めての方でも気軽に参加できる内容になっています。\r\r"
    L"当日は、ユーザーの皆さまに新しい機能をお試しいただきます。\r"
    L"事前にシュミレーションを行い、会場での案内の流れを確認しましょう。\r\r"
    L"参加者とのコミニュケーションを大切にし、ユーザの声を次の改善につなげます。\r\r"
    L"準備のため、金曜日までに参加人数ををお知らせください。\r"
    L"ご協力のほど、よろしくお願いいたします。";
constexpr UINT_PTR refresh = 1;
const wchar_t formats[] = L"テキスト・Markdown (*.txt;*.md;*.markdown)\0*.txt;*.md;*.markdown\0すべてのファイル\0*.*\0";

bool isMarkdown(const std::wstring& name) {
    const auto ext = std::filesystem::path(name).extension().wstring();
    return !_wcsicmp(ext.c_str(), L".md") || !_wcsicmp(ext.c_str(), L".markdown");
}

void selectRange(HWND edit, long start, long end) {
    CHARRANGE range{start, end};
    SendMessageW(edit, EM_EXSETSEL, 0, LPARAM(&range));
}
void decorate(HWND edit, bool active, bool clear = false) {
    CHARFORMAT2W fmt{sizeof(CHARFORMAT2W)};
    fmt.dwMask = CFM_BACKCOLOR | CFM_UNDERLINE | CFM_UNDERLINETYPE | CFM_COLOR;
    fmt.crTextColor = clear ? RGB(34,42,55) : RGB(163,45,33);
    fmt.dwEffects = clear ? CFE_AUTOBACKCOLOR : CFE_UNDERLINE;
    fmt.crBackColor = active ? RGB(255,220,156) : RGB(255,244,234);
    fmt.bUnderlineType = clear ? CFU_UNDERLINENONE : CFU_UNDERLINE;
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, LPARAM(&fmt));
}
}

LRESULT CALLBACK Window::editorMessages(HWND target,UINT msg,WPARAM w,LPARAM l,
                                        UINT_PTR id,DWORD_PTR context) {
    auto& view = *reinterpret_cast<Window*>(context);
    if (msg == WM_PASTE) return SendMessageW(target,EM_PASTESPECIAL,CF_UNICODETEXT,0);
    if (msg == WM_IME_STARTCOMPOSITION) {
        view.composing = true;
        InvalidateRect(view.hwnd,nullptr,FALSE);
        KillTimer(view.hwnd,refresh);
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(target,editorMessages,id);
    const auto result = DefSubclassProc(target,msg,w,l);
    if (msg == WM_IME_ENDCOMPOSITION) {
        view.composing = false;
        InvalidateRect(view.hwnd,nullptr,FALSE);
        if (view.pending) view.changed();
    }
    return result;
}

void Window::createEditor() {
    edit = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN,
        0,0,0,0,hwnd,HMENU(Edit),GetModuleHandleW(nullptr),nullptr);
    if (!edit) return;
    if (!SetWindowSubclass(edit,editorMessages,1,DWORD_PTR(this))) {
        DestroyWindow(edit);
        edit = nullptr;
        return;
    }
    SendMessageW(edit, EM_EXLIMITTEXT, 0, 4 * 1024 * 1024);
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, RGB(255,255,255));
    SendMessageW(edit, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO, 0);
    CHARFORMAT2W fmt{sizeof(CHARFORMAT2W)};
    fmt.dwMask = CFM_FACE | CFM_SIZE | CFM_CHARSET | CFM_COLOR;
    fmt.yHeight = 225; // 11.25 pt。96 dpi では全角1文字が約15 px。
    fmt.bCharSet = SHIFTJIS_CHARSET;
    fmt.crTextColor = RGB(34,42,55);
    wcscpy_s(fmt.szFaceName, L"Yu Gothic UI");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, LPARAM(&fmt));
    SendMessageW(edit, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_MOUSEEVENTS);
    layout();
    load(sample, L"体験会のご案内（サンプル）.txt");
}

std::wstring Window::read() const {
    // WM_GETTEXT の CRLF 展開を避け、編集部品の選択位置と一致させる。
    GETTEXTLENGTHEX size{ GTL_NUMCHARS | GTL_PRECISE, 1200 };
    LRESULT length = SendMessageW(edit, EM_GETTEXTLENGTHEX, WPARAM(&size), 0);
    std::wstring text(size_t(std::max<LRESULT>(length, 0)) + 1, L'\0');
    GETTEXTEX get{ DWORD(text.size() * sizeof(wchar_t)), GT_DEFAULT, 1200, nullptr, nullptr };
    auto copied = SendMessageW(edit, EM_GETTEXTEX, WPARAM(&get), LPARAM(text.data()));
    text.resize(size_t(copied));
    return text;
}

void Window::title() {
    SetWindowTextW(hwnd, ((dirty ? L"* " : L"") + filename + L"  —  文律").c_str());
}
void Window::load(std::wstring text, std::wstring name) {
    internal = true;
    filename = std::move(name);
    const auto br = text.find_first_of(L"\r\n");
    newline = (br == text.npos || text.compare(br, 2, L"\r\n") == 0) ? L"\r\n" : text.substr(br,1);
    // RTF の制御文字を含むファイルもプレーンテキストとして置換する。
    selectRange(edit, 0, -1);
    SendMessageW(edit, EM_REPLACESEL, FALSE, LPARAM(text.c_str()));
    selectRange(edit, 0, -1);
    PARAFORMAT2 para{sizeof(PARAFORMAT2)};
    para.dwMask = PFM_LINESPACING;
    para.bLineSpacingRule = 4;
    para.dyLineSpacing = 345; // 17.25 pt。96 dpi での行送りは23 px。
    SendMessageW(edit, EM_SETPARAFORMAT, 0, LPARAM(&para));
    selectRange(edit, 0, 0);
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
    dirty = false;
    internal = false;
    title();
    check(0, false);
}

void Window::open() {
    if (!confirm()) return;
    std::array<wchar_t,32768> path{};
    OPENFILENAMEW file{sizeof(OPENFILENAMEW)};
    file.hwndOwner = hwnd;
    file.lpstrFilter = formats;
    file.lpstrFile = path.data();
    file.nMaxFile = DWORD(path.size());
    file.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetOpenFileNameW(&file)) return;
    std::wstring data, error;
    if (!loadText(path.data(), data, error)) {
        MessageBoxW(hwnd,error.c_str(),L"原稿を開けません",MB_ICONWARNING);
        return;
    }
    load(std::move(data), std::filesystem::path(path.data()).filename().wstring());
}
bool Window::save() {
    std::array<wchar_t,32768> path{};
    wcscpy_s(path.data(),path.size(),filename.c_str());
    OPENFILENAMEW file{sizeof(OPENFILENAMEW)};
    file.hwndOwner = hwnd;
    file.lpstrFilter = formats;
    file.lpstrFile = path.data();
    file.nMaxFile = DWORD(path.size());
    file.lpstrDefExt = L"txt";
    file.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&file)) return false;
    std::wstring text, error;
    for (auto c : read()) {
        if (c == L'\r') text += newline;
        else text += c;
    }
    if (!saveText(path.data(), text, error)) {
        MessageBoxW(hwnd,error.c_str(),L"原稿を保存できません",MB_ICONWARNING);
        return false;
    }
    savedAs(std::filesystem::path(path.data()).filename().wstring());
    return true;
}

void Window::savedAs(std::wstring name) {
    const bool formatChanged = isMarkdown(filename) != isMarkdown(name);
    filename = std::move(name);
    dirty = false;
    title();
    // 名前を付けて保存すると、本文が同じでもコードや見出しの扱いが変わる。
    if (formatChanged) check(0, false);
    else InvalidateRect(hwnd, nullptr, FALSE);
}
bool Window::confirm() {
    if (!dirty) return true;
    auto answer = MessageBoxW(hwnd,L"編集中の原稿を保存しますか？",L"文律",
        MB_ICONQUESTION | MB_YESNOCANCEL);
    return answer == IDNO || (answer == IDYES && save());
}

void Window::changed() {
    if (internal) return;
    ++revision;
    if (!dirty) { dirty = true; title(); }
    pending = true;
    current = -1;
    issues.clear();
    lines.clear();
    if (!composing && !SetTimer(hwnd,refresh,400,nullptr)) check(0, false);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Window::check(long from, bool reveal, bool keepIgnored) {
    KillTimer(hwnd,refresh);
    if (composing) {
        pending = true;
        return;
    }
    pending = true;
    failed = partial = false;
    current = -1;
    issues.clear();
    lines.clear();
    snapshot = read();
    if (!keepIgnored) ignored.clear();
    try {
        worker.submit(hwnd,{snapshot,profile,isMarkdown(filename),++revision,from,reveal});
    } catch (...) {
        pending=false;
        failed=true;
    }
    InvalidateRect(hwnd,nullptr,FALSE);
}

void Window::accept(std::optional<Result> result) {
    if (!result || result->revision!=revision || !pending || composing) return;
    if (snapshot!=read()) { changed(); return; }
    pending=false;
    failed=result->state==State::failed;
    partial=result->state==State::partial;
    issues=std::move(result->issues);
    const auto from=result->from;
    // 意図した単一置換のときだけ、移動量が既知の見送り位置を引き継ぐ。
    if (!ignored.empty()) {
        std::set<std::tuple<long,std::wstring,std::wstring>> skipped;
        for (const auto& s:ignored) skipped.emplace(s.start,s.code,s.reason);
        std::erase_if(issues,[&](const Issue& i){ return skipped.contains({i.start,i.code,i.reason}); });
    }
    long line = 1;
    characters = 0;
    lines.clear();
    for (size_t pos = 0; pos < snapshot.size(); ++pos) {
        while (lines.size() < issues.size() && long(pos) == issues[lines.size()].start)
            lines.push_back(line);
        wchar_t c = snapshot[pos];
        if (c == L'\r') ++line;
        else if (!IS_LOW_SURROGATE(c)) ++characters;
    }
    lines.resize(issues.size(),line);
    paragraphs = line;
    top = 0;
    current = issues.empty() ? -1 : 0;
    if (from && current >= 0) {
        auto it = std::lower_bound(issues.begin(),issues.end(),from,
            [](const Issue& issue, long offset){return issue.start < offset;});
        if (it != issues.end()) current = int(it - issues.begin());
    }
    if (current >= box.rows) top = current - box.rows + 1;
    mark(result->reveal);
}

void Window::mark(bool reveal) {
    internal = true;
    POINT scroll{};
    CHARRANGE original{};
    SendMessageW(edit,EM_GETSCROLLPOS,0,LPARAM(&scroll));
    SendMessageW(edit,EM_EXGETSEL,0,LPARAM(&original));
    // 下線の更新をユーザーの「元に戻す」に混ぜない。
    IRichEditOle* ole = nullptr;
    ITextDocument* doc = nullptr;
    if (SendMessageW(edit,EM_GETOLEINTERFACE,0,LPARAM(&ole)) && ole) {
        ole->QueryInterface(IID_PPV_ARGS(&doc));
        ole->Release();
    }
    if (doc && SUCCEEDED(doc->Undo(tomSuspend,nullptr))) {
        SendMessageW(edit,WM_SETREDRAW,FALSE,0);
        selectRange(edit,0,-1);
        decorate(edit,false,true);
        // 大量の指摘がある原稿では、表示中の一覧を中心に下線を付ける。
        const int begin = issues.size() <= 300 ? 0 : std::max(0, current - 75);
        const int end = std::min(int(issues.size()),begin + 300);
        for (int i = begin; i < end; ++i) {
            if (i == current || issues[i].start == issues[i].end) continue;
            selectRange(edit,issues[i].start,issues[i].end);
            decorate(edit,false);
        }
        if (currentValid() && issues[current].start!=issues[current].end) {
            selectRange(edit,issues[current].start,issues[current].end);
            decorate(edit,true);
        }
        selectRange(edit,original.cpMin,original.cpMax);
        doc->Undo(tomResume,nullptr);
        SendMessageW(edit,WM_SETREDRAW,TRUE,0);
    }
    if (doc) doc->Release();
    SendMessageW(edit,EM_SETSCROLLPOS,0,LPARAM(&scroll));
    if (reveal && currentValid()) {
        const auto start = issues[current].start;
        selectRange(edit,start,start);
        SendMessageW(edit,EM_SCROLLCARET,0,0);
    }
    internal = false;
    InvalidateRect(edit,nullptr,FALSE);
    InvalidateRect(hwnd,nullptr,FALSE);
}

void Window::select(int index, bool reveal) {
    if (pending || issues.empty()) return;
    current = (index + int(issues.size())) % int(issues.size());
    top = std::clamp(top,std::max(0,current - box.rows + 1),current);
    mark(reveal);
}
void Window::apply(bool ignore) {
    if (!currentValid()) return;
    if (snapshot != read()) { check(0,false); return; }
    if (ignore) {
        ignored.push_back({issues[current].start,issues[current].code,issues[current].reason});
        issues.erase(issues.begin()+current);
        lines.erase(lines.begin()+current);
        current = std::min(current, int(issues.size()) - 1);
        top = std::min(top,std::max(0,int(issues.size()) - box.rows));
        mark(true);
        return;
    }
    const Issue issue = issues[current];
    if (issue.candidates.empty()) return;
    selectRange(edit,issue.start,issue.end);
    SendMessageW(edit, EM_STOPGROUPTYPING,0,0);
    SendMessageW(edit, EM_REPLACESEL,TRUE,LPARAM(issue.after.c_str()));
    const auto delta = long(issue.after.size()) - (issue.end - issue.start);
    std::erase_if(ignored,[&](const auto& s){return issue.start<=s.start && s.start<issue.end;});
    for (auto& s : ignored) if (s.start >= issue.end) s.start += delta;
    check(issue.start + long(issue.after.size()),true,true);
    SetFocus(edit);
}

void Window::exportReport(ReportScope scope) {
    if (!canExport() || (scope == ReportScope::selected && !currentValid())) return;
    try {
        // 入力・再校正とメニュー操作が前後しても古い指摘と新しい原稿を組み合わせない。
        if (read()!=snapshot) { changed(); return; }
        const auto report = formatReport(snapshot,profiles[profile],issues,lines,scope,current,partial);
        if (report.empty() || !copyReport(hwnd,report)) {
            MessageBoxW(hwnd,L"コピーできませんでした。少し待ってからもう一度お試しください。",
                L"校正結果のコピー",MB_ICONWARNING);
            return;
        }
    } catch (...) {
        MessageBoxW(hwnd,L"コピーする文章を作成できませんでした。",L"校正結果のコピー",MB_ICONWARNING);
        return;
    }
    const wchar_t* message = scope == ReportScope::manuscript ? L"原稿と指摘をコピーしました" :
        scope == ReportScope::findings ? L"指摘一覧をコピーしました" : L"選択中の指摘をコピーしました";
    if (SetTimer(hwnd,copyTimer,2500,nullptr)) {
        copyNotice = message;
        InvalidateRect(hwnd,&box.status,FALSE);
    } else {
        MessageBoxW(hwnd,message,L"校正結果のコピー",MB_ICONINFORMATION);
    }
}

void Window::run(int command) {
    if (composing && (command >= FirstResult || (command >= Check && command <= Candidate))) return;
    if (command >= FirstResult) { select(command - FirstResult); return; }
    switch (command) {
    case CopyManuscript: exportReport(ReportScope::manuscript); break;
    case CopyFindings: exportReport(ReportScope::findings); break;
    case CopySelected: exportReport(ReportScope::selected); break;
    case ZoomSmall: case ZoomNormal: case ZoomLarge:
        // 文字書式を変えると原稿が編集済みになるため、表示倍率だけを変える。
        if (!SendMessageW(edit,EM_SETZOOM,manuscriptZoom[command-ZoomSmall],100))
            MessageBoxW(hwnd,L"表示倍率を変更できませんでした。",L"本文の表示倍率",MB_ICONWARNING);
        break;
    case More: case Profile: case CopyOptions:
        if (!composing) showMenu(command);
        break;
    case Update: if (!composing && !updateJob.valid()) beginUpdate(); break;
    case New: if (confirm()) load(L"",L"無題.txt"); break;
    case Example: if (confirm()) load(sample,L"体験会のご案内（サンプル）.txt"); break;
    case Open: open(); break;
    case Save: save(); break;
    case Quit: SendMessageW(hwnd,WM_CLOSE,0,0); break;
    case Undo: SendMessageW(edit,EM_UNDO,0,0); break;
    case Redo: SendMessageW(edit,EM_REDO,0,0); break;
    case Cut: SendMessageW(edit,WM_CUT,0,0); break;
    case Copy: SendMessageW(edit,WM_COPY,0,0); break;
    case Paste: SendMessageW(edit,EM_PASTESPECIAL,CF_UNICODETEXT,0); break;
    case SelectAll: selectRange(edit,0,-1); break;
    case Previous: select(current - 1); break;
    case Next: select(current + 1); break;
    case Check: check(); break;
    case Apply: apply(false); break;
    case Ignore: apply(true); break;
    case Candidate:
        if (currentValid() && issues[current].choiceCount()>1) {
            auto& item=issues[current];
            auto& options=item.candidates.empty() ? item.guidance : item.candidates;
            std::rotate(options.begin(),options.begin()+1,options.end());
            if (!item.candidates.empty()) item.after=item.candidates.front();
            InvalidateRect(hwnd,nullptr,FALSE);
        }
        break;
    case General: case Official: case Technical: case PublicRelations:
        if (int(profile) != command - General) {
            profile = command - General;
            check();
        }
        break;
    case About:
        MessageBoxW(hwnd, L"文律（ぶんりつ）  " BUNRITSU_VERSION L"\n日本語の文章校正・校閲\n\n"
            L"原稿は端末内で処理します。\n推測による候補は内容を確認してから適用してください。",
            L"文律について",MB_OK | MB_ICONINFORMATION);
        break;
    }
}

void Window::pickAtCaret() {
    if (!currentValid()) return;
    CHARRANGE range{};
    SendMessageW(edit,EM_EXGETSEL,0,LPARAM(&range));
    if (range.cpMin != range.cpMax) return;
    auto found = std::find_if(issues.begin(),issues.end(),
        [range](const Issue& issue){ return issue.start <= range.cpMin && issue.end > range.cpMin; });
    if (found != issues.end() && found->start <= range.cpMin)
        select(int(found-issues.begin()),false);
}

LRESULT CALLBACK Window::dispatch(HWND target,UINT msg,WPARAM w,LPARAM l) {
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(target,GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->hwnd = target;
        SetWindowLongPtrW(target,GWLP_USERDATA,LONG_PTR(self));
    }
    return self ? self->handle(msg,w,l) : DefWindowProcW(target,msg,w,l);
}

int Window::hit(POINT pt) const {
    for (const Button& b : buttons)
        if (b.enabled && PtInRect(&b.rect,pt)) return b.command;
    return 0;
}
LRESULT Window::handle(UINT msg, WPARAM w, LPARAM l) {
    POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    switch (msg) {
    case WM_CREATE:
        dpi = GetDpiForWindow(hwnd);
        icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),
            IMAGE_ICON,64,64,LR_SHARED));
        createEditor();
        return edit ? 0 : -1;
    case WM_SIZE: if (edit && w != SIZE_MINIMIZED) layout(); return 0;
    case WM_SETFOCUS: if (edit) SetFocus(edit); return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l);
        info->ptMinTrackSize = {px(892), px(604)};
        return 0;
    }
    case WM_DPICHANGED: {
        dpi = LOWORD(w);
        auto& rect = *reinterpret_cast<RECT*>(l);
        SetWindowPos(hwnd,nullptr,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd,&ps);
        paint(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int cmd = hit(pt);
        if (cmd != hovered) {
            hovered = cmd;
            TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&track);
            InvalidateRect(hwnd,nullptr,FALSE);
        }
        if (cmd) SetCursor(LoadCursorW(nullptr,IDC_HAND));
        return 0;
    }
    case WM_MOUSELEAVE: hovered = 0; InvalidateRect(hwnd,nullptr,FALSE); return 0;
    case WM_LBUTTONDOWN:
        pressed = hit(pt);
        if (pressed) SetCapture(hwnd);
        else if (PtInRect(&box.paper,pt)) SetFocus(edit);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        const int action = pressed;
        pressed = 0;
        if (GetCapture() == hwnd) ReleaseCapture();
        InvalidateRect(hwnd,nullptr,FALSE);
        if (action && action == hit(pt)) run(action);
        return 0;
    }
    case WM_CAPTURECHANGED: pressed = 0; return 0;
    case WM_MOUSEWHEEL:
        ScreenToClient(hwnd,&pt);
        if (PtInRect(&box.results,pt)) {
            if (issues.size() > size_t(box.rows)) {
                top = std::clamp(top - GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * 2,
                    0, int(issues.size()) - box.rows);
                InvalidateRect(hwnd,nullptr,FALSE);
            }
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(w) == Edit) {
            if (HIWORD(w) == EN_CHANGE) changed();
            else if (HIWORD(w) == EN_MAXTEXT)
                MessageBoxW(hwnd,L"原稿の文字数が上限を超えました。",L"文律",MB_ICONWARNING);
        } else run(LOWORD(w));
        return 0;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR*>(l)->code == EN_MSGFILTER && !internal &&
            reinterpret_cast<MSGFILTER*>(l)->msg == WM_LBUTTONUP)
            PostMessageW(hwnd,WM_APP+1,0,0);
        return 0;
    case WM_APP+1:
        pickAtCaret();
        return 0;
    case WM_TIMER:
        if (w == copyTimer) {
            KillTimer(hwnd,copyTimer);
            copyNotice = nullptr;
            InvalidateRect(hwnd,&box.status,FALSE);
        }
        if (w == refresh && pending && !composing) check(0,false);
        if (w == updateTimer && !composing && IsWindowEnabled(hwnd)) receiveUpdate();
        return 0;
    case WM_CLOSE: if (confirm()) DestroyWindow(hwnd); return 0;
    case Worker::ready: accept(worker.take()); return 0;
    case WM_DESTROY:
        KillTimer(hwnd,refresh);
        KillTimer(hwnd,updateTimer);
        KillTimer(hwnd,copyTimer);
        stopUpdate.request_stop();
        worker.stop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
