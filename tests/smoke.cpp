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
    if (issues.size() != 5 || current != 0 || failed) return 10;
    auto dc = GetDC(hwnd);
    auto canvas = CreateCompatibleDC(dc);
    auto w = box.toolbar.right, h = box.status.bottom;
    auto bitmap = CreateCompatibleBitmap(dc,w,h);
    auto saved = SelectObject(canvas,bitmap);
    paint(canvas);
    SetViewportOrgEx(canvas,box.editor.left,box.editor.top,nullptr);
    SendMessageW(edit,WM_PRINTCLIENT,WPARAM(canvas),PRF_CLIENT | PRF_ERASEBKGND);
    SelectObject(canvas,saved);
    const bool ok = preview.empty() || writePreview(preview,bitmap,w,h);
    DeleteObject(bitmap);
    DeleteDC(canvas);
    ReleaseDC(hwnd,dc);
    if (!ok) return 11;
    auto dispatchCommand = [&](int id){SendMessageW(hwnd,WM_COMMAND,id,0);};
    dispatchCommand(Next);
    if (current != 1) return 12;
    dispatchCommand(Previous);
    if (current != 0) return 13;
    const auto original = snapshot;
    dispatchCommand(Ignore);
    if (issues.size()!=4 || read()!=original) return 14;
    dispatchCommand(Check);
    if (issues.size()!=5) return 15;
    const auto pos = issues[1].start;
    SendMessageW(edit,EM_SETSEL,pos,pos);
    pickAtCaret();
    if (current != 1) return 25;
    dispatchCommand(Ignore);
    dispatchCommand(Previous);
    dispatchCommand(Apply);
    if (issues.size()!=3 || !dirty || read().find(L"拝見しました。") == std::wstring::npos) return 16;
    for (const auto& issue : issues) if (issue.before==L"シュミレーション") return 26;
    dispatchCommand(Check);
    if (issues.size()!=4) return 27;
    dispatchCommand(Undo);
    if (read()!=original) return 17;

    load(L"📄 見出し\r\n資料をを送る。\r\n次の行",L"確認用.txt");
    if (issues.size()!=1 || lines.front()!=2) return 18;
    dispatchCommand(Apply);
    if (read() != L"📄 見出し\r資料を送る。\r次の行") return 19;
    load(L"Githubの更新",L"技術.txt");
    if (!issues.empty()) return 20;
    dispatchCommand(Technical);
    if (issues.size()!=1 || issues[0].after!=L"GitHub") return 21;
    load(L"申請書および添付資料",L"公用文.txt");
    dispatchCommand(Official);
    if (issues.size()!=1 || issues[0].after!=L"及び") return 22;
    SendMessageW(edit,EM_SETSEL,0,-1);
    SendMessageW(edit,EM_REPLACESEL,TRUE,LPARAM(L"差し替えた原稿"));
    dispatchCommand(Apply);
    if (read()!=L"差し替えた原稿") return 23;
    dispatchCommand(Check);
    if (!issues.empty() || failed) return 24;
    load(L"表題\n資料をを配布\n",L"LF.txt");
    if (newline!=L"\n" || read()!=L"表題\r資料をを配布\r" || lines.size()!=1 || lines[0]!=2) return 28;
    load(L"",L"空.txt");
    if (!read().empty() || !issues.empty()) return 29;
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
    if (composing || pending || issues.size()!=1 || issues[0].before!=L"をを") return 31;
    return 0;
}
}
