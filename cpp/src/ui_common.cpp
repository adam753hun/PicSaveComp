// Közös felület-segédek: betűk, ikon, vezérlők, fájl-/mappaválasztó.
// EN: Shared UI helpers: fonts, icon, controls, file/folder pickers.
#include "ui.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace psc::ui {

HINSTANCE g_inst = nullptr;
HFONT g_font = nullptr, g_fontBold = nullptr;
int g_dpi = 96;

HFONT MakeFont(int pt, bool bold, const wchar_t* face) {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

void InitCommon(HINSTANCE inst) {
    g_inst = inst;
    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_UPDOWN_CLASS};
    InitCommonControlsEx(&icc);
    NONCLIENTMETRICSW ncm{sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    g_font = MakeFont(9, false);
    g_fontBold = MakeFont(9, true);
}

HICON AppIcon(int size) {
    return (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
}

HWND Ctl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD exStyle) {
    HWND h = CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, parent,
                             (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

int TextW(const std::wstring& s, HFONT f) {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, f ? f : g_font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return sz.cx;
}

void Move(HWND h, int x, int y, int w, int hgt) { SetWindowPos(h, nullptr, x, y, w, hgt, SWP_NOZORDER | SWP_NOACTIVATE); }

std::wstring GetText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}

std::vector<std::wstring> PickFiles(HWND owner, bool multi, bool anyImage, const wchar_t* title) {
    std::vector<std::wstring> r;
    ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return r;
    COMDLG_FILTERSPEC jpeg[] = {{L"JPEG", L"*.jpg;*.jpeg;*.jpe;*.jfif"}, {L"Minden fájl", L"*.*"}};
    COMDLG_FILTERSPEC img[] = {{L"Képek", L"*.jpg;*.jpeg;*.jpe;*.jfif;*.png;*.bmp;*.tif;*.tiff"}, {L"Minden fájl", L"*.*"}};
    d->SetFileTypes(2, anyImage ? img : jpeg);
    DWORD opt = 0;
    d->GetOptions(&opt);
    d->SetOptions(opt | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | (multi ? FOS_ALLOWMULTISELECT : 0));
    d->SetTitle(title);
    if (FAILED(d->Show(owner))) return r;
    ComPtr<IShellItemArray> items;
    if (FAILED(d->GetResults(&items))) return r;
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n; i++) {
        ComPtr<IShellItem> it;
        PWSTR p = nullptr;
        if (SUCCEEDED(items->GetItemAt(i, &it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
            r.push_back(p);
            CoTaskMemFree(p);
        }
    }
    return r;
}

std::wstring PickFolder(HWND owner, const wchar_t* title) {
    ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return L"";
    DWORD opt = 0;
    d->GetOptions(&opt);
    d->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(title);
    if (FAILED(d->Show(owner))) return L"";
    ComPtr<IShellItem> it;
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(d->GetResult(&it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
        r = p;
        CoTaskMemFree(p);
    }
    return r;
}

}  // namespace psc::ui
