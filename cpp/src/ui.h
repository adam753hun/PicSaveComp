// PicSaveComp (C++) – felület (Win32, közös controls v6).
// EN: PicSaveComp (C++) – user interface (Win32, common controls v6).
#pragma once
#include "engine.h"
#include <commctrl.h>
#include <string>
#include <vector>

namespace psc::ui {

extern HINSTANCE g_inst;
extern HFONT g_font, g_fontBold;
extern int g_dpi;

inline int S(int v) { return MulDiv(v, g_dpi, 96); }
HFONT MakeFont(int pt, bool bold, const wchar_t* face = L"Segoe UI");
HICON AppIcon(int size);
HWND Ctl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD exStyle = 0);
int TextW(const std::wstring& s, HFONT f = nullptr);
void Move(HWND h, int x, int y, int w, int hgt);
std::wstring GetText(HWND h);
std::vector<std::wstring> PickFiles(HWND owner, bool multi, bool anyImage, const wchar_t* title);
std::wstring PickFolder(HWND owner, const wchar_t* title);

// ablakok  EN: windows
void InitCommon(HINSTANCE inst);
int RunGui();
void ShowCompare(HWND owner, const std::wstring& a, const std::wstring& b, bool hasInfo, const std::wstring& enc, double ssim);
void ShowAbout(HWND owner);
void ShowHelp(HWND owner);
void RegisterNavWindow(HWND h, bool add);   // Tab/Enter/Esc kezelés (IsDialogMessage)  EN: Tab/Enter/Esc handling (IsDialogMessage)
bool HandleHelpKeys(MSG& msg);

}  // namespace psc::ui
