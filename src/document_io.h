#pragma once

#include <string>

namespace bunritsu {

// 最大4 MiBのUTF-8原稿を扱う。改行は変換せず、先頭のBOMは読み飛ばす。
// 失敗時はtextを維持し、errorに表示用の理由を返す。
bool loadText(const std::wstring& path, std::wstring& text, std::wstring& error);

// 同じディレクトリにBOMなしのUTF-8で書き終えてから、保存先と置き換える。
bool saveText(const std::wstring& path, const std::wstring& text, std::wstring& error);

} // namespace bunritsu
