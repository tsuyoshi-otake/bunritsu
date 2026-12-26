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
    // 通信せずに通常幅と最小幅のボタン、更新処理中の二重操作防止を確認する。
    const auto updateButton = [&](int width, bool enabled) {
        box.toolbar.right = px(width);
        paint(canvas);
        const int profileLeft = box.toolbar.right - px(294);
        for (const auto& button : buttons) {
            if (button.command != Update) continue;
            const auto r = button.rect;
            return r.right < profileLeft && r.left > px(450) && r.left < r.right &&
                hit({(r.left+r.right)/2, (r.top+r.bottom)/2}) == (enabled ? Update : 0) &&
                hit({profileLeft+1, px(30)}) == Profile;
        }
        return false;
    };
    wchar_t label[64]{};
    bool ready = GetMenuStringW(GetMenu(hwnd),Update,label,64,MF_BYCOMMAND)>0 &&
        std::wstring_view(label).starts_with(L"アップデート") &&
        updateButton(1220,true) && updateButton(876,true) && updateButton(945,true);
    std::promise<UpdateResult> inFlight;
    updateJob = inFlight.get_future();
    ready = ready && updateButton(1220,false) && updateButton(876,false);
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
    if (!ready) return 45;
    auto dispatchCommand = [&](int id){SendMessageW(hwnd,WM_COMMAND,id,0);};
    dispatchCommand(Next);
    if (current != 1) return 12;
    dispatchCommand(Previous);
    if (current != 0) return 13;
    const auto original = snapshot;
    dispatchCommand(Ignore);
    if (issues.size()+1!=initial || read()!=original) return 14;
    dispatchCommand(Check);
    if (!settle() || issues.size()!=initial) return 15;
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
    dispatchCommand(Official);
    if (!settle() || find(L"および",L"及び")<0) return 22;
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
    if (!pending) return 32;
    SendMessageW(edit, WM_IME_STARTCOMPOSITION,0,0);
    if (!composing) return 33;
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(Edit,EN_CHANGE), LPARAM(edit));
    SendMessageW(hwnd, WM_TIMER,1,0);
    if (!pending || !issues.empty()) return 30;
    SendMessageW(edit, WM_IME_ENDCOMPOSITION,0,0);
    SendMessageW(hwnd, WM_TIMER,1,0);
    if (composing || !settle() || issues.size()!=1 || issues[0].before!=L"をを") return 31;
    return 0;
}
}
