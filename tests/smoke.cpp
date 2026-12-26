#include "window.h"
#include <windowsx.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace bunritsu {
namespace {
using Microsoft::WRL::ComPtr;
// 非表示のテスト画面のみを描画する。既存のファイルには書き込まない。
bool writePreview(const std::wstring& path,HBITMAP bitmap,UINT width,UINT height) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> input;
    ComPtr<IWICStream> file;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateBitmapFromHBITMAP(bitmap,nullptr,WICBitmapIgnoreAlpha,&input)) &&
        SUCCEEDED(factory->CreateStream(&file)) &&
        SUCCEEDED(file->InitializeFromFilename(path.c_str(),GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)) &&
        SUCCEEDED(encoder->Initialize(file.Get(),WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width,height)) && SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
        SUCCEEDED(frame->WriteSource(input.Get(),nullptr)) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
}

int Window::test(const std::wstring& preview) {
    const auto settle = [&]() {
        if (pending) accept(worker.take(std::chrono::seconds(30)));
        return !pending && !partial && !failed;
    };
    const auto find = [&](const std::wstring& original, const std::wstring& replacement) {
        for(int i=0; i<int(issues.size()); ++i)
            if(issues[i].before==original && issues[i].after==replacement) return i;
        return -1;
    };
    if (!settle() || issues.size()<5 || current!=0) return 10;
    const auto initial=issues.size();
    if (find(L"拝見させていただき",L"拝見し")<0 ||
        find(L"コミニュケーション",L"コミュニケーション")<0 ||
        find(L"ユーザ",L"ユーザー")<0 || find(L"をを",L"を")<0) return 34;
    auto dc = GetDC(hwnd);
    auto canvas = CreateCompatibleDC(dc);
    auto w = box.toolbar.right, h = box.status.bottom;
    auto bitmap = CreateCompatibleBitmap(dc,w,h);
    auto saved = SelectObject(canvas,bitmap);
    // 旧メニューバーと開始ボタンを廃止し、各表示幅でボタンが重ならないことを確認する。
    const auto toolbar = [&](int width, bool enabled) {
        box.toolbar.right = px(width);
        paint(canvas);
        int controls=0;
        for (const auto& button : buttons) {
            const auto& r = button.rect;
            const int id = button.command;
            if (id == Check || r.right <= r.left || r.bottom <= r.top) return false;
            if (id == Profile || id == More || id == Update || id == CopyManuscript || id == CopyOptions) {
                const auto center = POINT{(r.left+r.right)/2, (r.top+r.bottom)/2};
                if (hit(center) != ((id==Update && !enabled) ? 0 : id)) return false;
                for (const auto& other : buttons) {
                    RECT overlap{};
                    if (&button!=&other && IntersectRect(&overlap,&r,&other.rect)) return false;
                }
                ++controls;
            }
        }
        return controls==5;
    };
    bool ready = !GetMenu(hwnd) && canExport();
    const auto originalPanel = box.results;
    for (int width : {876,935,936,1009,1010,1087,1088,1220}) {
        box.results.right = box.results.left + px(width<1088 ? 356 : 414);
        ready = ready && toolbar(width,true);
    }
    box.results = originalPanel;
    std::promise<UpdateResult> inFlight;
    updateJob = inFlight.get_future();
    ready = ready && toolbar(1220,false) && toolbar(876,false);
    inFlight.set_value(UpdateResult{});
    updateJob.get();
    box.toolbar.right = w;
    paint(canvas);
    SetViewportOrgEx(canvas,box.editor.left,box.editor.top,nullptr);
    SendMessageW(edit,WM_PRINTCLIENT,WPARAM(canvas),PRF_CLIENT | PRF_ERASEBKGND);
    SelectObject(canvas,saved);
    const bool ok = preview.empty() || writePreview(preview,bitmap,w,h);
    DeleteObject(bitmap);
    DeleteDC(canvas);
    ReleaseDC(hwnd,dc);
    if (!ok) return 11;
    if (!ready) return 48;
    auto dispatchCommand = [&](int id){SendMessageW(hwnd,WM_COMMAND,id,0);};
    dispatchCommand(Next);
    if (current != 1) return 12;
    dispatchCommand(Previous);
    if (current != 0) return 13;
    const auto original = snapshot;
    const auto beforeZoom = revision;
    for (int zoom : {ZoomSmall,ZoomLarge,ZoomNormal}) {
        dispatchCommand(zoom);
        int numerator{}, denominator{};
        SendMessageW(edit,EM_GETZOOM,WPARAM(&numerator),LPARAM(&denominator));
        const int percent = denominator ? MulDiv(numerator,100,denominator) : 100;
        if (percent!=manuscriptZoom[zoom-ZoomSmall] || read()!=original || dirty || revision!=beforeZoom ||
            issues.size()!=initial || current!=0 || pending) return 53;
    }
    dispatchCommand(Ignore);
    if (issues.size()+1!=initial || read()!=original) return 14;
    const auto beforeRepeat = revision;
    dispatchCommand(General);
    if (revision!=beforeRepeat || pending || issues.size()+1!=initial || ignored.empty()) return 49;
    const auto list = formatReport(snapshot,profiles[profile],issues,lines,ReportScope::findings,current,partial);
    if (list.empty() || list.find(L"拝見させていただき")!=list.npos) return 50;
    dispatchCommand(Check);
    if (!settle() || issues.size()!=initial || !ignored.empty()) return 15;
    int second=find(L"シュミレーション",L"シミュレーション");
    if (second<0) return 35;
    const auto pos = issues[second].start;
    const auto skippedCode = issues[second].code;
    SendMessageW(edit,EM_SETSEL,pos,pos);
    pickAtCaret();
    if (current != second) return 25;
    dispatchCommand(Ignore);
    select(find(L"拝見させていただき",L"拝見し"));
    dispatchCommand(Apply);
    if (!settle() || !dirty || read().find(L"拝見しました。") == std::wstring::npos) return 16;
    for (const auto& issue : issues) if (issue.before==L"シュミレーション" && issue.code==skippedCode) return 26;
    dispatchCommand(Check);
    if (!settle() || find(L"シュミレーション",L"シミュレーション")<0) return 27;
    dispatchCommand(Undo);
    if (read()!=original) return 17;

    load(L"📄 見出し\r\n資料をを送る。\r\n次の行",L"確認用.txt");
    // 移植元も同じ助詞の範囲に、別の理由で2つの指摘を出す。片方を適用すれば両方が解消する。
    if (!settle() || issues.size()!=2 || lines.size()!=2 || lines[0]!=2 || lines[1]!=2) return 18;
    for (const auto& issue : issues) {
        if (issue.start!=9 || issue.end!=11 || issue.before!=L"をを" || issue.after!=L"を") return 45;
        if (issue.code!=L"double-particle" && issue.code!=L"idiom-usage") return 46;
    }
    if (issues[0].code==issues[1].code) return 47;
    dispatchCommand(Apply);
    if (!settle() || !issues.empty() || read() != L"📄 見出し\r資料を送る。\r次の行") return 19;
    load(L"Githubの更新",L"技術.txt");
    dispatchCommand(Technical);
    if (!settle() || find(L"Github",L"GitHub")<0) return 21;
    load(L"申請書および添付資料",L"公用文.txt");
    if (!settle() || find(L"および",L"及び")>=0) return 51;
    const auto beforeSwitch = revision;
    dispatchCommand(Official);
    if (!pending || canExport() || revision!=beforeSwitch+1 || !settle() ||
        !canExport() || find(L"および",L"及び")<0) return 22;
    const auto report = formatReport(snapshot,profiles[profile],issues,lines,ReportScope::manuscript,current,partial);
    if (report.find(L"校正基準：告示・通知")==report.npos || report.find(L"申請書および添付資料")==report.npos ||
        report.find(L"候補：「及び」")==report.npos) return 52;
    SendMessageW(edit,EM_SETSEL,0,-1);
    SendMessageW(edit,EM_REPLACESEL,TRUE,LPARAM(L"差し替えた原稿"));
    dispatchCommand(Apply);
    if (read()!=L"差し替えた原稿") return 23;
    dispatchCommand(Check);
    if (!settle() || !issues.empty()) return 24;
    dispatchCommand(General);
    load(L"🙂\r\n毎日の火事を分担する。",L"文脈.txt");
    if (!settle() || find(L"火事",L"家事")<0) return 36;
    load(L"📘 " L"\x60" L"資料をを" L"\x60" L" と資料をを比較。",L"文書.md");
    if(!settle() || issues.size()!=1 || issues[0].start!=13) return 37;
    savedAs(L"文書.txt");
    if (!settle() || dirty) return 38;
    // この文では別途、離れた助詞についての助言が出る。即時に直せる2箇所を位置で確認する。
    std::vector<long> duplicatePositions;
    for (const auto& issue : issues)
        if (issue.before==L"をを" && issue.after==L"を") duplicatePositions.push_back(issue.start);
    if (duplicatePositions!=std::vector<long>{6,13}) return 40;
    savedAs(L"文書.MARKDOWN");
    if (!settle() || dirty || issues.size()!=1 || issues[0].start!=13) return 39;
    load(L"資料の作成の手順の確認をお願いします。",L"助言.txt");
    if (!settle()) return 41;
    int advice = -1;
    for (int i=0; i<int(issues.size()); ++i)
        if (issues[i].code==L"no-particle-chain") advice=i;
    if (advice<0 || !issues[advice].candidates.empty() || issues[advice].guidance.size()<2) return 42;
    select(advice);
    const auto note = issues[advice].guidance.front();
    const auto kept = read();
    dispatchCommand(Candidate);
    if (issues[advice].guidance.front()==note) return 43;
    dispatchCommand(Apply);
    if (read()!=kept || dirty) return 44;
    load(L"表題\n資料をを配布\n",L"LF.txt");
    if (!settle() || newline!=L"\n" || read()!=L"表題\r資料をを配布\r" || lines.size()!=1 || lines[0]!=2) return 28;
    load(L"",L"空.txt");
    if (!settle() || !read().empty() || !issues.empty()) return 29;
    // OS の入力方式によらず、変換中はタイマーが届いても校正しない。
    SendMessageW(edit, EM_REPLACESEL,TRUE,LPARAM(L"資料をを送信"));
    if (!pending || canExport()) return 32;
    SendMessageW(edit, WM_IME_STARTCOMPOSITION,0,0);
    if (!composing) return 33;
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(Edit,EN_CHANGE), LPARAM(edit));
    SendMessageW(hwnd, WM_TIMER,1,0);
    if (!pending || !issues.empty()) return 30;
    SendMessageW(edit, WM_IME_ENDCOMPOSITION,0,0);
    SendMessageW(hwnd, WM_TIMER,1,0);
    if (composing || !settle() || !canExport() || issues.size()!=1 || issues[0].before!=L"をを") return 31;
    return 0;
}
}
