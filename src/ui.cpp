#include "window.h"
#include <algorithm>
#include <map>

namespace bunritsu {
namespace {
constexpr COLORREF ink = RGB(34,43,57), muted = RGB(89,103,121), light = RGB(231,235,239);
constexpr COLORREF red = RGB(184,63,50), paperWhite = RGB(255,255,255), edge = RGB(211,218,225);
constexpr COLORREF wash = RGB(255,244,239), teal = RGB(16,112,103);
constexpr COLORREF categoryInk[] = {ink,red,RGB(157,87,14),RGB(72,85,173),teal,RGB(105,70,159)};
constexpr COLORREF categoryTint[] = {paperWhite,RGB(252,233,230),RGB(255,241,217),
    RGB(233,238,253),RGB(223,245,240),RGB(240,234,251)};

class Canvas {
    HDC dest, dc;
    HBITMAP image;
    HGDIOBJ old;
    int width, height, dpi;
    std::map<int,HFONT> fonts;
public:
    Canvas(HWND window,HDC target,int scale) : dest(target),dpi(scale) {
        RECT client{};
        GetClientRect(window,&client);
        width = client.right;
        height = client.bottom;
        dc = CreateCompatibleDC(target);
        image = CreateCompatibleBitmap(target,width,height);
        old = SelectObject(dc,image);
        SetBkMode(dc,TRANSPARENT);
    }
    ~Canvas() {
        BitBlt(dest,0,0,width,height,dc,0,0,SRCCOPY);
        SelectObject(dc,old);
        DeleteObject(image);
        DeleteDC(dc);
        for (const auto& entry : fonts) DeleteObject(entry.second);
    }
    void drawIcon(HICON icon,int x,int y,int size) {
        DrawIconEx(dc,x,y,icon,size,size,0,nullptr,DI_NORMAL);
    }
    void fill(RECT rect,COLORREF c) {
        SetDCBrushColor(dc,c);
        FillRect(dc,&rect,HBRUSH(GetStockObject(DC_BRUSH)));
    }
    void panel(RECT rect,COLORREF c,COLORREF border,int radius = 5) {
        SetDCBrushColor(dc,c);
        SetDCPenColor(dc,border);
        auto brush = SelectObject(dc,GetStockObject(DC_BRUSH));
        auto pen = SelectObject(dc,GetStockObject(DC_PEN));
        int d = MulDiv(2*radius,dpi,96);
        RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,d,d);
        SelectObject(dc,brush);
        SelectObject(dc,pen);
    }
    void text(RECT rect,const std::wstring& s,int size,COLORREF color,bool bold=false,
              unsigned align=DT_LEFT,bool glyph=false) {
        const int key = size*4 + int(bold) + 2*int(glyph);
        auto& font = fonts[key];
        if (!font) font = CreateFontW(-MulDiv(size,dpi,96),0,0,0,bold ? FW_BOLD : FW_NORMAL,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY,DEFAULT_PITCH,glyph ? L"Segoe MDL2 Assets" : L"Yu Gothic UI");
        auto prev = SelectObject(dc,font);
        SetTextColor(dc,color);
        const UINT mode = (align & DT_WORDBREAK) ? 0 : DT_SINGLELINE | DT_VCENTER;
        DrawTextW(dc,s.c_str(),int(s.size()),&rect,align | mode | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc,prev);
    }
};
}

void Window::layout() {
    RECT client{};
    GetClientRect(hwnd,&client);
    int w = client.right, h = client.bottom;
    int gap = px(14), y = px(64), footer = h-px(34);
    int split = w - std::clamp(w*34/100,px(356),px(478)) - gap;
    box.toolbar = {0,0,w,y};
    box.paper = {gap,y+gap,split-gap,footer};
    box.results = {split,y+gap,w-gap,footer};
    box.status = {gap,footer,w-gap,h};
    auto& d = box.paper;
    box.editor = {d.left+px(22), d.top+px(62), d.right-px(18), d.bottom-px(19)};
    auto& r = box.results;
    box.detail = {r.left,r.bottom-px(192),r.right,r.bottom};
    box.list = {r.left+1,r.top+px(50),r.right-1,box.detail.top};
    box.rowHeight = px(56);
    box.rows = std::max(1,int(box.list.bottom - box.list.top)/box.rowHeight);
    top = std::clamp(top,0,std::max(0,int(issues.size()) - box.rows));
    auto& e = box.editor;
    MoveWindow(edit,e.left,e.top,std::max(1L,e.right-e.left),std::max(1L,e.bottom-e.top),TRUE);
    InvalidateRect(hwnd,nullptr,FALSE);
}

void Window::paint(HDC dc) {
    Canvas g(hwnd,dc,dpi);
    buttons.clear();
    const int w = box.toolbar.right, h = box.toolbar.bottom;
    const int pad = px(18);
    auto rect = [&](int left,int y,int width,int height) -> RECT {
        return {left,y,left+px(width),y+px(height)};
    };
    auto button = [&](RECT pos,int cmd,const std::wstring& label,const wchar_t* symbol,
                      bool accent=false,bool outline=false,bool enabled=true) {
        const bool hover = hovered == cmd && enabled;
        const bool down = cmd == pressed && hover;
        const COLORREF bg = !enabled ? light : accent ?
            (down ? RGB(131,41,31) : hover ? RGB(162,48,36) : red) :
            down ? edge : hover ? RGB(237,241,245) : paperWhite;
        const COLORREF fg = !enabled ? RGB(150,160,168) : accent ? paperWhite : ink;
        if (accent || outline || hover) g.panel(pos,bg,outline && enabled ? edge : bg,5);
        buttons.push_back({pos,cmd,enabled});
        if (symbol && label.empty()) {
            g.text(pos,symbol,14,fg,false,DT_CENTER,true);
        } else {
            if (symbol) {
                RECT glyph = pos;
                glyph.left += px(6);
                glyph.right = glyph.left + px(26);
                g.text(glyph,symbol,16,fg,false,DT_CENTER,true);
                pos.left += px(25);
            }
            g.text(pos,label,14,fg,accent,DT_CENTER);
        }
    };
    g.fill({0,0,w,box.status.bottom},RGB(238,241,245));
    g.fill(box.toolbar,paperWhite);
    g.fill({0,h-1,w,h},edge);
    g.drawIcon(icon,px(20),px(17),px(30));
    g.text(rect(px(61),0,62,63),L"文律",21,ink,true);
    g.fill({px(130),px(17),px(130)+1,h-px(17)},edge);
    button(rect(px(144),px(12),81,40),New,L"新規",L"\uE710");
    button(rect(px(225),px(12),81,40),Open,L"開く",L"\uE838");
    button(rect(px(306),px(12),81,40),Save,L"保存",L"\uE74E");
    g.fill({px(398),px(17),px(398)+1,h-px(17)},edge);
    const int x = w - px(204);
    const bool narrow = w < px(936), compact = w < px(1010);
    button(rect(px(411),px(12),narrow ? 40 : 112,40),Undo,narrow ? L"" : L"元に戻す",L"\uE7A7",
        false,false,SendMessageW(edit,EM_CANUNDO,0,0)!=0);
    const wchar_t* action = !updateJob.valid() ? (compact ? L"更新" : L"アップデート") :
        (downloading ? (compact ? L"取得中" : L"ダウンロード中") : L"確認中");
    button(rect(px(narrow ? 458 : 530),px(12),compact ? 70 : 144,40),Update,action,compact ? nullptr : L"\uE895",
        false,true,!updateJob.valid());

    // 自動校正の状態は操作ボタンと区別する。幅が狭いときは基準名だけを表示する。
    const bool label = w >= px(1088);
    const int statusX = x - px(label ? 192 : 110);
    const bool waiting = composing || pending;
    const auto statusColor = waiting ? muted : failed || partial ? red : teal;
    const auto statusText = composing ? L"変換中" : pending ? L"校正中" :
        failed ? L"校正失敗" : partial ? L"一部校正" : L"自動校正";
    g.panel(rect(statusX,px(28),8,8),statusColor,statusColor,4);
    g.text(rect(statusX+px(16),0,64,63),statusText,14,statusColor,true);
    g.fill({statusX+px(93),px(21),statusX+px(93)+1,h-px(21)},edge);
    if (label) g.text(rect(x-px(79),0,75,63),L"校正基準",14,muted);
    RECT choice = rect(x,px(13),132,38);
    buttons.push_back({choice,Profile,!composing});
    g.panel(choice,hovered==Profile ? light : paperWhite,edge);
    g.text(rect(x+px(14),px(13),85,38),profiles[profile],14,ink,true);
    g.text(rect(x+px(97),px(13),31,38),L"\uE70D",12,muted,false,DT_CENTER,true);
    button(rect(w-px(58),px(13),40,38),More,L"",L"\uE712",false,false,!composing);

    const auto& p = box.paper;
    const auto& r = box.results;
    const auto& l = box.list;
    const auto& d = box.detail;
    g.panel(p,paperWhite,edge,6);
    g.panel(r,paperWhite,edge,6);
    g.fill({p.left+1,l.top-1,p.right-1,l.top},light);
    g.fill({r.left+1,l.top-1,r.right-1,l.top},light);
    g.text(rect(p.left+pad,p.top,23,50),L"\uE8A5",17,muted,false,DT_LEFT,true);
    g.text({p.left+px(43),p.top,p.right-px(88),l.top},filename,14,ink,true);
    if (dirty) g.text({p.right-px(90),p.top,p.right-pad,l.top},L"未保存",13,red,true,DT_RIGHT);
    const bool slim = r.right-r.left < px(395);
    const int titleX = r.left+px(slim ? 12 : 17);
    const bool longCount = issues.size()>999;
    const bool shortTitle = slim && longCount;
    g.text(rect(titleX,r.top,76,50),shortTitle ? L"指摘" : L"校正結果",slim ? 14 : 15,ink,true);
    const auto count = pending ? std::wstring(L"…") : std::to_wstring(issues.size())+L"件";
    RECT pill = rect(titleX+px(shortTitle ? 36 : slim ? 66 : 72),r.top+px(13),
                     longCount ? 68 : slim ? 42 : 46,24);
    g.panel(pill,currentValid() ? wash : light,currentValid() ? wash : light,11);
    g.text(pill,count,slim ? 12 : 13,currentValid() ? red : muted,true,DT_CENTER);
    const int arrow = slim ? 26 : 30;
    const int firstArrow = r.right-px(2*arrow+(slim ? 14 : 20));
    button(rect(firstArrow,r.top+px(10),arrow,30),Previous,L"",L"\uE70E",false,true,currentValid());
    button(rect(firstArrow+px(arrow+4),r.top+px(10),arrow,30),Next,L"",L"\uE70D",false,true,currentValid());

    const bool enabled = canExport();
    const int end = firstArrow-px(slim ? 7 : 12);
    const int split = end-px(slim ? 25 : 28);
    const int left = std::max<int>(pill.right+px(7),end-px(slim ? 150 : 170));
    const int y1 = r.top+px(10), y2 = y1+px(30);
    const auto color = !enabled ? RGB(135,146,158) : teal;
    const bool over = enabled && (hovered==CopyManuscript || hovered==CopyOptions);
    g.panel({left,y1,end,y2},!enabled ? light : over ? RGB(222,242,238) : RGB(241,249,247),
            enabled ? RGB(174,211,203) : light);
    g.fill({split,y1+px(5),split+1,y2-px(5)},enabled ? RGB(174,211,203) : edge);
    g.text({left,y1,split,y2},L"原稿と指摘をコピー",slim ? 12 : 14,color,true,DT_CENTER);
    g.text({split,y1,end,y2},L"\uE70D",11,color,false,DT_CENTER,true);
    buttons.push_back({{left,y1,split,y2},CopyManuscript,enabled});
    buttons.push_back({{split,y1,end,y2},CopyOptions,enabled});

    if (!currentValid()) {
        const auto info = failed ? L"校正できませんでした" : pending ? L"原稿を確認しています" :
            snapshot.empty() ? L"原稿を入力してください" : L"残りの指摘はありません";
        g.text(l,info,16,muted,true,DT_CENTER);
    }
    for (int i = top; i < std::min(int(issues.size()),top+box.rows); ++i) {
        const auto& issue = issues[i];
        int y = l.top + box.rowHeight*(i-top);
        int x0 = l.left+pad;
        int cmd = FirstResult + i;
        RECT row{l.left,y,l.right,y+box.rowHeight};
        buttons.push_back({row,cmd,true});
        if (i == current) {
            g.fill(row,wash);
            g.fill({l.left,y,l.left+px(4),row.bottom},red);
        } else if (hovered == cmd) g.fill(row,RGB(244,247,250));
        const auto id = issue.category;
        int badgeWidth = int(wcslen(categories[id]))*12+14;
        auto badge = rect(x0,y+px(6),badgeWidth,19);
        g.panel(badge,categoryTint[id],categoryTint[id],4);
        g.text(badge,categories[id],12,categoryInk[id],true,DT_CENTER);
        g.text({badge.right+px(9),badge.top,l.right-px(74),badge.bottom},issue.label,12,muted);
        g.text({l.right-px(84),badge.top,l.right-pad,badge.bottom},std::to_wstring(lines[i])+L" 行",12,muted,false,DT_RIGHT);
        auto mid = std::min<LONG>(x0+px(6+int(issue.before.size())*14), (l.right+l.left)/2-px(12));
        RECT before{x0,y+px(26),mid,row.bottom-px(5)};
        g.text(before,issue.before.empty() ? L"挿入" : issue.before,14,ink);
        g.text({mid,before.top,mid+px(25),before.bottom},L"→",14,muted,false,DT_CENTER);
        g.text({mid+px(30),before.top,l.right-pad,before.bottom},issue.candidates.empty() ?
            L"確認" : issue.after.empty() ? L"削除" : issue.after,14,teal,true);
        g.fill({l.left,row.bottom-1,l.right,row.bottom},light);
    }
    if (int(issues.size())>box.rows) {
        int len = l.bottom - l.top;
        int size = std::max(px(14),len * box.rows / int(issues.size()));
        int y = l.top + MulDiv(len-size,top,int(issues.size())-box.rows);
        g.fill({l.right-px(4),y,l.right-px(1),y+size},RGB(182,191,201));
    }
    g.fill({d.left+1,d.top,d.right-1,d.top+1},edge);
    int dx = d.left+pad;
    if (currentValid()) {
        const auto& item = issues[current];
        const bool canApply=!item.candidates.empty();
        g.text(rect(dx,d.top+px(8),100,29),canApply ? L"修正候補" : L"確認事項",13,muted,true);
        g.text({d.left+px(120),d.top+px(8),d.right-pad,d.top+px(37)},
            std::to_wstring(current+1) + L"  /  " + std::to_wstring(issues.size()),13,muted,false,DT_RIGHT);
        const bool multiple=item.choiceCount()>1;
        g.text({dx,d.top+px(35),d.right-pad-(multiple?px(116):0),d.top+px(68)},
            !canApply ? item.label : item.after.empty() ? L"削除" : item.after,18,teal,true);
        if (multiple)
            button(rect(d.right-pad-px(110),d.top+px(36),110,31),Candidate,L"次候補 Ctrl+J",nullptr,false,true);
        const auto& description = item.guidance.empty() ? item.reason : item.guidance.front();
        g.text({dx,d.top+px(68),d.right-pad,d.bottom-px(59)},description,14,ink,false,DT_WORDBREAK);
        int y = d.bottom-px(56);
        button({dx,y,dx+px(112),y+px(38)},Ignore,L"見送る",nullptr,false,true);
        button({dx+px(123),y,d.right-pad,y+px(38)},Apply,L"修正する   Ctrl+Enter",L"\uE73E",true,false,canApply);
    } else {
        const auto note = failed ? L"F5 で再校正" : !ignored.empty() ? L"F5 で見送った指摘を再確認" :
            pending ? L"" : L"入力すると自動で校正します";
        g.text(d,note,14,muted,false,DT_CENTER);
    }
    RECT s = box.status;
    auto a = pending ? std::wstring(L"編集中") :
        std::to_wstring(characters) + L" 文字     " + std::to_wstring(paragraphs) + L" 行";
    g.text({s.left+px(4),s.top,s.left+px(220),s.bottom},a,13,muted);
    if (copyNotice) g.text(s,copyNotice,14,teal,true,DT_CENTER);
    else g.text(s,L"前の指摘  Shift+F7      次の指摘  F7      見送り  Ctrl+I",13,muted,false,DT_CENTER);
    g.text({s.right-px(231),s.top,s.right-px(5),s.bottom},partial ?
        L"一部のみ校正・辞書とモデルを確認" : L"UTF-8      端末内で校正",13,partial ? red : muted,false,DT_RIGHT);
}
}
