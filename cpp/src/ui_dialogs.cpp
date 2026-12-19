// Névjegy és Súgó ablak.
// EN: About and Help windows.
#include "ui.h"
#include "help_text.h"
#include <commdlg.h>
#include <richedit.h>
#include <algorithm>
#include <string>

namespace psc::ui {

// ================================================================ Névjegy  EN: About
namespace {

enum { ID_ABOUT_OK = 201 };
HWND g_about = nullptr;
HFONT g_aboutTitle = nullptr;
HICON g_aboutIcon = nullptr;

struct AboutRow { const wchar_t* k; std::wstring v; };
std::vector<AboutRow> AboutRows() {
    return {
        {L"Verzió:", std::wstring(kVersion) + L" (" + kEdition + L")"},
        {L"Dátum:", kBuildDate},
        {L"Készítette:", std::wstring(kAuthor) + L" (AI segítségével)"},
        {L"Cég:", kCompany},
        {L"Ország:", kCountry},
        {L"Kódolók:", L"Q-Tune (saját) • jpegli (Google, BSD licenc)"},
    };
}

void CloseAbout(HWND h) {
    HWND owner = GetWindow(h, GW_OWNER);
    if (owner) { EnableWindow(owner, TRUE); SetForegroundWindow(owner); }
    DestroyWindow(h);
}

LRESULT CALLBACK AboutProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
            SetBkMode(dc, TRANSPARENT);
            int x0 = S(26), y = S(20);
            DrawIconEx(dc, x0, y + S(6), g_aboutIcon, S(48), S(48), 0, nullptr, DI_NORMAL);
            int tx = x0 + S(64);
            SelectObject(dc, g_aboutTitle);
            SetTextColor(dc, RGB(32, 64, 128));
            TextOutW(dc, tx, y, kAppName, (int)wcslen(kAppName));
            SelectObject(dc, g_font);
            SetTextColor(dc, RGB(105, 105, 105));
            const wchar_t* sub = L"Érzékelés-alapú JPEG újratömörítő";
            TextOutW(dc, tx, y + S(40), sub, (int)wcslen(sub));
            y += S(74);
            SetTextColor(dc, RGB(0, 0, 0));
            for (auto& r : AboutRows()) {
                SelectObject(dc, g_fontBold);
                TextOutW(dc, x0, y, r.k, (int)wcslen(r.k));
                SelectObject(dc, g_font);
                TextOutW(dc, x0 + S(96), y, r.v.c_str(), (int)r.v.size());
                y += S(22);
            }
            y += S(12);
            SetTextColor(dc, RGB(128, 128, 128));
            std::wstring foot = std::wstring(kCountry) + L" · By " + kAuthor + L" (AI segítségével) | © 2026";
            TextOutW(dc, x0, y, foot.c_str(), (int)foot.size());
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLORBTN: return (LRESULT)GetStockObject(WHITE_BRUSH);
        case WM_COMMAND:
            if (LOWORD(wp) == ID_ABOUT_OK || LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) CloseAbout(h);
            return 0;
        case WM_CLOSE:
            CloseAbout(h);
            return 0;
        case WM_DESTROY:
            RegisterNavWindow(h, false);
            g_about = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

void ShowAbout(HWND owner) {
    if (g_about) { SetForegroundWindow(g_about); return; }
    static bool reg = false;
    if (!reg) {
        reg = true;
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = AboutProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PicSaveCompAbout";
        RegisterClassExW(&wc);
        g_aboutTitle = MakeFont(20, true);
        g_aboutIcon = AppIcon(S(48));
    }
    std::wstring foot = std::wstring(kCountry) + L" · By " + kAuthor + L" (AI segítségével) | © 2026";
    int cw = std::max(S(96) + TextW(L"Q-Tune (saját) • jpegli (Google, BSD licenc)"), TextW(foot)) + S(52);
    int ch = S(20) + S(74) + 6 * S(22) + S(12) + S(20) + S(16) + S(28) + S(14);
    RECT r{0, 0, cw, ch};
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP;
    AdjustWindowRectEx(&r, style, FALSE, WS_EX_DLGMODALFRAME);
    RECT orc;
    GetWindowRect(owner, &orc);
    int w = r.right - r.left, hgt = r.bottom - r.top;
    g_about = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PicSaveCompAbout", L"Névjegy", style, orc.left + (orc.right - orc.left - w) / 2,
                              orc.top + (orc.bottom - orc.top - hgt) / 2, w, hgt, owner, nullptr, g_inst, nullptr);
    HWND ok = Ctl(g_about, L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_ABOUT_OK);
    Move(ok, cw - S(26) - S(90), ch - S(14) - S(28), S(90), S(28));
    RegisterNavWindow(g_about, true);
    EnableWindow(owner, FALSE);
    ShowWindow(g_about, SW_SHOW);
    SetFocus(ok);
}

// ================================================================ Súgó  EN: Help
namespace {

enum { ID_H_SEARCH = 251, ID_H_NEXT, ID_H_CLOSE, ID_H_LBL, ID_H_TEXT, ID_H_FOOT };
HWND g_help = nullptr, g_hSearch, g_hText, g_hFoot, g_hLbl, g_hNext, g_hClose;
LONG g_lastPos = 0;
bool g_notFound = false;
HBRUSH g_red = nullptr;

std::string Esc(const std::wstring& s) {
    std::string o;
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'{' || c == L'}') { o += '\\'; o += (char)c; }
        else if (c > 127) { o += "\\u" + std::to_string((int)(short)c) + "?"; }
        else o += (char)c;
    }
    return o;
}

std::string BuildRtf() {
    std::string sb = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Segoe UI;}{\\f1 Consolas;}}";
    sb += "{\\colortbl;\\red32\\green64\\blue128;\\red40\\green40\\blue40;\\red90\\green90\\blue90;}";
    sb += "\\f0\\fs20\\cf2 ";
    std::wstring text = kHelpText;
    while (!text.empty() && (text.front() == L'\n' || text.front() == L'\r')) text.erase(0, 1);
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        pos = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
        if (line.rfind(L"# ", 0) == 0)
            sb += "\\pard\\sb120\\sa120\\b\\fs32\\cf1 " + Esc(line.substr(2)) + "\\b0\\fs20\\cf2\\par ";
        else if (line.rfind(L"## ", 0) == 0)
            sb += "\\pard\\sb220\\sa80\\b\\fs24\\cf1 " + Esc(line.substr(3)) + "\\b0\\fs20\\cf2\\par ";
        else if (line.rfind(L"- ", 0) == 0) {
            std::wstring item = line.substr(2);
            bool numbered = item.size() > 1 && iswdigit(item[0]) && item[1] == L'.';
            sb += std::string(numbered ? "\\pard\\li360\\fi-200\\sa40 " : "\\pard\\li360\\fi-200\\sa40 \\u8226? ") + Esc(item) + "\\par ";
        } else if (line.rfind(L"  ", 0) == 0) {
            size_t f = line.find_first_not_of(L' ');
            sb += "\\pard\\li480\\sa40\\f1\\fs18\\cf3 " + Esc(line.substr(f)) + "\\f0\\fs20\\cf2\\par ";
        } else if (line.empty())
            sb += "\\pard\\sa0\\fs10\\par\\fs20 ";
        else
            sb += "\\pard\\sa80 " + Esc(line) + "\\par ";
    }
    sb += "\\pard\\sb220\\sa80\\b\\fs24\\cf1 " + Esc(L"Változások") + "\\b0\\fs20\\cf2\\par ";
    for (auto& c : kChangelog)
        sb += "\\pard\\li360\\fi-200\\sa40 \\u8226? \\b " + Esc(c.ver) + "\\b0  \\endash  " + Esc(c.text) + "\\par ";
    sb += "}";
    return sb;
}

void Find(bool advance) {
    std::wstring q = GetText(g_hSearch);
    if (q.empty()) { g_notFound = false; InvalidateRect(g_hSearch, nullptr, TRUE); return; }
    LONG len = (LONG)SendMessageW(g_hText, WM_GETTEXTLENGTH, 0, 0);
    LONG start = advance ? g_lastPos + 1 : g_lastPos;
    if (start >= len) start = 0;
    FINDTEXTEXW ft{};
    ft.chrg.cpMin = start;
    ft.chrg.cpMax = -1;
    ft.lpstrText = q.c_str();
    LONG i = (LONG)SendMessageW(g_hText, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft);
    if (i < 0 && start > 0) {
        ft.chrg.cpMin = 0;
        i = (LONG)SendMessageW(g_hText, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft);
    }
    g_notFound = i < 0;
    if (i >= 0) {
        g_lastPos = i;
        SendMessageW(g_hText, EM_EXSETSEL, 0, (LPARAM)&ft.chrgText);
        SendMessageW(g_hText, EM_SCROLLCARET, 0, 0);
    }
    InvalidateRect(g_hSearch, nullptr, TRUE);
}

void HelpLayout(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    int W = rc.right, H = rc.bottom, top = S(36), foot = S(24);
    int x = S(8);
    int lw = TextW(L"Keresés:") + S(4);
    Move(g_hLbl, x, S(11), lw, S(18));
    x += lw + S(4);
    Move(g_hSearch, x, S(7), S(260), S(23));
    x += S(266);
    int bw = TextW(L"Következő") + S(26);
    Move(g_hNext, x, S(6), bw, S(25));
    x += bw + S(4);
    Move(g_hClose, x, S(6), TextW(L"Bezárás") + S(26), S(25));
    Move(g_hText, S(16), top + S(8), W - S(16) - S(4), H - top - foot - S(12));
    Move(g_hFoot, 0, H - foot, W, foot);
}

LRESULT CALLBACK HelpProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            HelpLayout(h);
            return 0;
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(h, &rc);
            RECT top{0, 0, rc.right, S(36)}, body{0, S(36), rc.right, rc.bottom};
            FillRect((HDC)wp, &top, GetSysColorBrush(COLOR_BTNFACE));
            FillRect((HDC)wp, &body, (HBRUSH)GetStockObject(WHITE_BRUSH));
            return 1;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            SetBkMode(dc, TRANSPARENT);
            if ((HWND)lp == g_hFoot) { SetTextColor(dc, RGB(128, 128, 128)); return (LRESULT)GetStockObject(WHITE_BRUSH); }
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        case WM_CTLCOLOREDIT:
            if ((HWND)lp == g_hSearch && g_notFound) {
                SetBkColor((HDC)wp, RGB(255, 220, 220));
                return (LRESULT)g_red;
            }
            break;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case ID_H_SEARCH:
                    if (HIWORD(wp) == EN_CHANGE) { g_lastPos = 0; Find(false); }
                    return 0;
                case ID_H_NEXT:
                case IDOK: Find(true); return 0;
                case ID_H_CLOSE:
                case IDCANCEL: ShowWindow(h, SW_HIDE); return 0;
            }
            return 0;
        case WM_CLOSE:
            ShowWindow(h, SW_HIDE);   // csak elrejtjük, így legközelebb gyorsan nyílik  EN: only hidden, so it opens quickly next time
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

bool HandleHelpKeys(MSG& msg) {
    if (!g_help || msg.message != WM_KEYDOWN || GetAncestor(msg.hwnd, GA_ROOT) != g_help) return false;
    if (msg.wParam == VK_F3) { Find(true); return true; }
    if (msg.wParam == 'F' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SetFocus(g_hSearch);
        SendMessageW(g_hSearch, EM_SETSEL, 0, -1);
        return true;
    }
    return false;
}

void ShowHelp(HWND owner) {
    if (!g_help) {
        LoadLibraryW(L"Msftedit.dll");
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = HelpProc;
        wc.hInstance = g_inst;
        wc.hIcon = AppIcon(GetSystemMetrics(SM_CXICON));
        wc.hIconSm = AppIcon(GetSystemMetrics(SM_CXSMICON));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PicSaveCompHelp";
        RegisterClassExW(&wc);
        g_red = CreateSolidBrush(RGB(255, 220, 220));
        RECT orc;
        GetWindowRect(owner, &orc);
        int w = S(780), hgt = S(760);
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        hgt = std::min(hgt, (int)(wa.bottom - wa.top));
        int x = orc.left + (orc.right - orc.left - w) / 2, y = std::max((int)wa.top, (int)(orc.top + (orc.bottom - orc.top - hgt) / 2));
        std::wstring title = std::wstring(kAppName) + L" – Segítség";
        g_help = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, hgt, owner, nullptr, g_inst, nullptr);
        g_hLbl = Ctl(g_help, L"STATIC", L"Keresés:", 0, ID_H_LBL);
        g_hSearch = Ctl(g_help, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_H_SEARCH, WS_EX_CLIENTEDGE);
        g_hNext = Ctl(g_help, L"BUTTON", L"Következő", WS_TABSTOP | BS_PUSHBUTTON, ID_H_NEXT);
        g_hClose = Ctl(g_help, L"BUTTON", L"Bezárás", WS_TABSTOP | BS_PUSHBUTTON, ID_H_CLOSE);
        g_hText = Ctl(g_help, MSFTEDIT_CLASS, L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL | ES_AUTOVSCROLL, ID_H_TEXT);
        std::wstring foot = std::wstring(kAppName) + L" " + kVersion + L" · " + kCountry + L" · By " + kAuthor + L" (AI segítségével) | © 2026";
        g_hFoot = Ctl(g_help, L"STATIC", foot.c_str(), SS_CENTER | SS_CENTERIMAGE, ID_H_FOOT);
        SendMessageW(g_hText, EM_SETBKGNDCOLOR, 0, RGB(255, 255, 255));
        std::string rtf = BuildRtf();
        SETTEXTEX st{ST_DEFAULT, CP_ACP};
        SendMessageW(g_hText, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)rtf.c_str());
        SendMessageW(g_hText, EM_SETSEL, 0, 0);
        HelpLayout(g_help);
        RegisterNavWindow(g_help, true);
    }
    if (!IsWindowVisible(g_help)) ShowWindow(g_help, SW_SHOW);
    SetForegroundWindow(g_help);
    SetFocus(g_hSearch);
}

}  // namespace psc::ui
