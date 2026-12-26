#pragma once

#include "proof.h"
#include <windows.h>
#include <span>
#include <string_view>

namespace bunritsu {

enum class ReportScope { manuscript, findings, selected };

// 同じ原稿から得た位置順の指摘と、各指摘の行番号（1始まり）を渡す。
// current は0始まり。対象なし、または位置の不整合なら空文字列を返す。
std::wstring formatReport(std::wstring_view text, std::wstring_view profile,
    std::span<const Issue> issues, std::span<const int> lines,
    ReportScope scope, int current, bool partial);

// 整形済みの CRLF テキストを Windows のクリップボードに渡す。
bool copyReport(HWND owner, std::wstring_view report) noexcept;

} // namespace bunritsu
