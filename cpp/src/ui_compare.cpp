// Összehasonlító ablak: szinkron nagyítás/mozgatás; egymás mellett, osztott és különbség nézet.
// EN: Compare window: synchronized zoom/pan; side-by-side, split and difference views.
#include "ui.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>

namespace psc::ui {

namespace {

const double kZoomSteps[] = {0.05, 0.0625, 0.083, 0.1, 0.125, 0.167, 0.25, 0.333, 0.5, 0.667, 0.75, 1, 1.5, 2, 3, 4, 6, 8, 12, 16};
enum Mode { M_SIDE = 0, M_SPLIT = 1, M_DIFF = 2 };
enum {
    ID_PICK_A = 301, ID_PICK_B, ID_MODE0, ID_MODE1, ID_MODE2, ID_FIT, ID_Z1, ID_Z2, ID_Z4, ID_ZOUT, ID_ZIN, ID_ZLBL, ID_STATUS, ID_LBLVIEW,
    ID_PANE_A = 501, ID_PANE_B = 502
};
constexpr UINT WM_APP_SSIM = WM_APP + 20;
const COLORREF kBg = RGB(30, 30, 30), kBar = RGB(43, 43, 43);

// 32 bites DIB-szekció memória-DC-ben (gyors StretchBlt forrás).
// EN: 32-bit DIB section in a memory DC (fast StretchBlt source).
struct Dib {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr, old = nullptr;
    int w = 0, h = 0;
    uint32_t* px = nullptr;
    bool Create(int W, int H) {
        Free();
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = W;
        bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) return false;
        dc = CreateCompatibleDC(nullptr);
        old = (HBITMAP)SelectObject(dc, bmp);
        w = W; h = H;
        px = (uint32_t*)bits;
        return true;
    }
    void Free() {
        if (dc) { SelectObject(dc, old); DeleteDC(dc); dc = nullptr; }
        if (bmp) { DeleteObject(bmp); bmp = nullptr; }
        px = nullptr; w = h = 0;
    }
    ~Dib() { Free(); }
};

struct CompareWin {
    HWND hwnd = nullptr, paneA = nullptr, paneB = nullptr, status = nullptr, zoomLbl = nullptr;
    HWND modeBtn[3] = {};
    std::vector<HWND> toolbar;
    std::wstring pathA, pathB;
    Raster ra, rb;
    Dib dibA, dibB, dibDiff;
    bool loaded = false, diffReady = false;
    bool hasInfo = false;
    std::wstring infoEnc;
    double infoSsim = 0;
    std::wstring nameA = L"(nincs kép)", metaA, nameB = L"(nincs kép)", metaB, bigPct = L"–", small1 = L"megtakarítás", small2;
    COLORREF bigColor = RGB(255, 255, 255);
    double zoom = 1, cx = 0, cy = 0, split = 0.5;
    bool fit = true;
    int mode = M_SIDE;
    bool dragging = false, draggingSplit = false;
    POINT last{};
    HFONT fTitle, fName, fBig, fLabel;
    HBRUSH brBar, brFace;
    int headerH, barH, statusH;
};

const wchar_t* kClass = L"PicSaveCompCompare";
const wchar_t* kPaneClass = L"PicSaveCompView";

CompareWin* From(HWND h) { return (CompareWin*)GetWindowLongPtrW(h, GWLP_USERDATA); }

void Redraw(CompareWin* w);

SIZE PaneSize(CompareWin* w) {
    RECT r;
    GetClientRect(w->paneA, &r);
    return {r.right, r.bottom};
}

void ClampCenter(CompareWin* w) {
    SIZE s = PaneSize(w);
    double hw = s.cx / 2.0 / w->zoom, hh = s.cy / 2.0 / w->zoom;
    double iw = w->ra.w, ih = w->ra.h;
    w->cx = std::min(std::max(w->cx, std::min(hw, iw / 2)), std::max(iw - hw, iw / 2));
    w->cy = std::min(std::max(w->cy, std::min(hh, ih / 2)), std::max(ih - hh, ih / 2));
}

void Fit(CompareWin* w) {
    if (!w->loaded) return;
    SIZE s = PaneSize(w);
    if (s.cx < 10 || s.cy < 10) return;
    w->zoom = std::min((double)s.cx / w->ra.w, (double)s.cy / w->ra.h);
    w->cx = w->ra.w / 2.0;
    w->cy = w->ra.h / 2.0;
    w->fit = true;
    Redraw(w);
}

void SetZoom(CompareWin* w, double z, const POINT* at) {
    if (!w->loaded) return;
    if (at) {
        SIZE s = PaneSize(w);
        double ix = w->cx + (at->x - s.cx / 2.0) / w->zoom, iy = w->cy + (at->y - s.cy / 2.0) / w->zoom;
        w->cx = ix - (at->x - s.cx / 2.0) / z;
        w->cy = iy - (at->y - s.cy / 2.0) / z;
    }
    w->zoom = z;
    w->fit = false;
    Redraw(w);
}

void StepZoom(CompareWin* w, int dir, const POINT* at) {
    double next = 0;
    if (dir > 0) { for (double z : kZoomSteps) if (z > w->zoom * 1.001) { next = z; break; } }
    else { for (double z : kZoomSteps) if (z < w->zoom / 1.001) next = z; }
    if (next == 0) next = dir > 0 ? kZoomSteps[std::size(kZoomSteps) - 1] : kZoomSteps[0];
    SetZoom(w, next, at);
}

void Redraw(CompareWin* w) {
    if (w->loaded) ClampCenter(w);
    SetWindowTextW(w->zoomLbl, FmtDec(w->zoom * 100, 0).append(L"%").c_str());
    InvalidateRect(w->paneA, nullptr, FALSE);
    InvalidateRect(w->paneB, nullptr, FALSE);
}

void Layout(CompareWin* w) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    // eszközsor  EN: toolbar
    int x = S(6), y = w->headerH + S(5), bh = S(26);
    for (HWND h : w->toolbar) {
        wchar_t cls[16];
        GetClassNameW(h, cls, 16);
        std::wstring t = GetText(h);
        bool isStatic = _wcsicmp(cls, L"Static") == 0;
        bool isRadio = (GetWindowLongW(h, GWL_STYLE) & 0xF) == BS_AUTORADIOBUTTON;
        int tw = TextW(t) + (isStatic ? S(6) : isRadio ? S(24) : S(22));
        if (h == w->zoomLbl) tw = S(60);
        int yy = isStatic || isRadio ? y + S(4) : y;
        Move(h, x, yy, tw, isStatic || isRadio ? S(20) : bh);
        x += tw + (isStatic ? S(2) : S(4));
        if (GetDlgCtrlID(h) == ID_MODE2 || GetDlgCtrlID(h) == ID_PICK_B) x += S(14);
    }
    int top = w->headerH + w->barH;
    int ph = H - top - w->statusH;
    Move(w->status, 0, H - w->statusH, W, w->statusH);
    if (w->mode == M_SIDE) {
        int half = (W - S(4)) / 2;
        Move(w->paneA, 0, top, half, ph);
        Move(w->paneB, half + S(4), top, W - half - S(4), ph);
        ShowWindow(w->paneB, SW_SHOWNA);
    } else {
        Move(w->paneA, 0, top, W, ph);
        ShowWindow(w->paneB, SW_HIDE);
    }
    InvalidateRect(w->hwnd, nullptr, FALSE);
}

void SetMode(CompareWin* w, int m) {
    w->mode = m;
    for (int i = 0; i < 3; i++) SendMessageW(w->modeBtn[i], BM_SETCHECK, i == m ? BST_CHECKED : BST_UNCHECKED, 0);
    Layout(w);
    if (w->fit) Fit(w); else Redraw(w);
}

void ToDib(const Raster& r, Dib& d) {
    d.Create(r.w, r.h);
    const uint8_t* s = r.data.data();
    ParallelFor(r.h, [&](int y) {
        uint32_t* o = d.px + (size_t)y * r.w;
        const uint8_t* p = s + (size_t)y * r.w * r.ch;
        for (int x = 0; x < r.w; x++, p += r.ch)
            o[x] = r.ch == 3 ? (0xFF000000u | (p[0] << 16) | (p[1] << 8) | p[2]) : (0xFF000000u | (p[0] << 16) | (p[0] << 8) | p[0]);
    });
}

void MakeDiff(CompareWin* w) {
    if (w->diffReady) return;
    int W = w->ra.w, H = w->ra.h;
    w->dibDiff.Create(W, H);
    const Raster &a = w->ra, &b = w->rb;
    ParallelFor(H, [&](int y) {
        int by = std::min(b.h - 1, (int)((int64_t)y * b.h / H));
        for (int x = 0; x < W; x++) {
            int bx = std::min(b.w - 1, (int)((int64_t)x * b.w / W));
            const uint8_t* pa = &a.data[((size_t)y * W + x) * 3];
            const uint8_t* pb = &b.data[((size_t)by * b.w + bx) * 3];
            int d = (std::abs(pa[2] - pb[2]) * 114 + std::abs(pa[1] - pb[1]) * 587 + std::abs(pa[0] - pb[0]) * 299) / 1000;
            uint32_t v = (uint32_t)std::min(255, d * 10);
            w->dibDiff.px[(size_t)y * W + x] = 0xFF000000u | (v << 16) | (v << 8) | v;
        }
    });
    w->diffReady = true;
}

void SetCard(std::wstring& name, std::wstring& meta, const std::wstring& path, int iw, int ih) {
    name = FileName(path);
    meta = std::to_wstring(iw) + L"×" + std::to_wstring(ih) + L" px   •   " + FmtSize(FileSize(path));
}

void AppendMeta(CompareWin* w, const std::wstring& enc, double ssim) {
    std::wstring t = w->metaB;
    size_t p = t.find(L"   •   kódoló");
    if (p == std::wstring::npos) p = t.find(L"   •   SSIM");
    if (p != std::wstring::npos) t.resize(p);
    if (!enc.empty()) t += L"   •   kódoló: " + enc;
    t += L"   •   SSIM " + FmtDec(ssim, 4);
    w->metaB = t;
    RECT r{0, 0, 30000, w->headerH};
    InvalidateRect(w->hwnd, &r, FALSE);
}

bool Load2(CompareWin* w, const std::wstring& a, const std::wstring& b) {
    HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Raster ra, rb;
    bool ok = LoadImageFile(a, ra, true) && LoadImageFile(b, rb, true);
    SetCursor(old);
    if (!ok) { MessageBoxW(w->hwnd, L"A kép nem olvasható.", kAppName, MB_OK | MB_ICONWARNING); return false; }
    w->pathA = a; w->pathB = b;
    w->ra = std::move(ra); w->rb = std::move(rb);
    ToDib(w->ra, w->dibA);
    ToDib(w->rb, w->dibB);
    w->diffReady = false;
    w->loaded = true;
    SetWindowTextW(w->hwnd, (L"Összehasonlítás – " + FileName(a)).c_str());
    SetCard(w->nameA, w->metaA, a, w->ra.w, w->ra.h);
    SetCard(w->nameB, w->metaB, b, w->rb.w, w->rb.h);
    int64_t sa = FileSize(a), sb = FileSize(b), diff = sa - sb;
    double pct = sa > 0 ? (double)diff / sa : 0;
    w->bigPct = diff >= 0 ? L"−" + FmtPct(pct) : L"+" + FmtPct(-pct);
    w->bigColor = diff >= 0 ? RGB(76, 217, 100) : RGB(255, 107, 107);
    w->small1 = diff >= 0 ? FmtSize(diff) + L" megtakarítás" : FmtSize(-diff) + L" növekedés";
    w->small2 = FmtSize(sa) + L" → " + FmtSize(sb);
    if (w->hasInfo) {
        AppendMeta(w, w->infoEnc, w->infoSsim);
    } else if (w->ra.w == w->rb.w && w->ra.h == w->rb.h) {
        HWND h = w->hwnd;
        std::wstring pa = a, pb = b;
        std::thread([h, pa, pb] {
            Raster x, y;
            if (!LoadImageFile(pa, x) || !LoadImageFile(pb, y)) return;
            double s, p1;
            SsimRef(Luma(x), x.w, x.h).Compare(Luma(y), s, p1);
            auto* v = new double(s);
            if (!PostMessageW(h, WM_APP_SSIM, 0, (LPARAM)v)) delete v;
        }).detach();
    }
    w->cx = w->ra.w / 2.0;
    w->cy = w->ra.h / 2.0;
    InvalidateRect(w->hwnd, nullptr, FALSE);
    Fit(w);
    return true;
}

void Pick(CompareWin* w, bool first) {
    auto f = PickFiles(w->hwnd, false, true, L"Kép kiválasztása");
    if (f.empty()) return;
    if (first) w->pathA = f[0]; else w->pathB = f[0];
    if (!w->pathA.empty() && !w->pathB.empty()) {
        Load2(w, w->pathA, w->pathB);
    } else {
        Raster r;
        if (LoadImageFile(f[0], r)) {
            if (first) SetCard(w->nameA, w->metaA, f[0], r.w, r.h);
            else SetCard(w->nameB, w->metaB, f[0], r.w, r.h);
        }
        InvalidateRect(w->hwnd, nullptr, FALSE);
    }
}

// ---------------------------------------------------------------- rajzolás  EN: drawing
void DrawView(CompareWin* w, HDC dst, const Dib& img, int pw, int ph) {
    double x0 = w->cx - pw / 2.0 / w->zoom, y0 = w->cy - ph / 2.0 / w->zoom;
    int sx = std::max(0, (int)std::floor(x0)), sy = std::max(0, (int)std::floor(y0));
    int ex = std::min(img.w, (int)std::ceil(x0 + pw / w->zoom) + 1), ey = std::min(img.h, (int)std::ceil(y0 + ph / w->zoom) + 1);
    if (ex <= sx || ey <= sy) return;
    int dx = (int)std::lround((sx - x0) * w->zoom), dy = (int)std::lround((sy - y0) * w->zoom);
    int dw = (int)std::lround((ex - x0) * w->zoom) - dx, dh = (int)std::lround((ey - y0) * w->zoom) - dy;
    SetStretchBltMode(dst, w->zoom >= 1 ? COLORONCOLOR : HALFTONE);
    SetBrushOrgEx(dst, 0, 0, nullptr);
    StretchBlt(dst, dx, dy, dw, dh, img.dc, sx, sy, ex - sx, ey - sy, SRCCOPY);
}

void DrawLabel(CompareWin* w, HDC dc, const std::wstring& t, int x, int y, bool right) {
    HGDIOBJ of = SelectObject(dc, w->fLabel);
    SIZE sz;
    GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
    int lx = right ? x - sz.cx - S(10) : x;
    RECT r{lx, y, lx + sz.cx + S(10), y + sz.cy + S(4)};
    HBRUSH b = CreateSolidBrush(RGB(12, 12, 12));
    FillRect(dc, &r, b);
    DeleteObject(b);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, lx + S(5), y + S(2), t.c_str(), (int)t.size());
    SelectObject(dc, of);
}

void PaintPane(CompareWin* w, HWND pane, HDC hdc) {
    RECT rc;
    GetClientRect(pane, &rc);
    int pw = rc.right, ph = rc.bottom;
    if (pw <= 0 || ph <= 0) return;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bb = CreateCompatibleBitmap(hdc, pw, ph);
    HGDIOBJ ob = SelectObject(mem, bb);
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    bool isA = pane == w->paneA;
    if (!w->loaded) {
        if (isA) {
            SelectObject(mem, g_font);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(150, 150, 150));
            std::wstring t = L"Válassz két képet az „Eredeti…” és „Feldolgozott…” gombokkal.";
            TextOutW(mem, S(12), S(12), t.c_str(), (int)t.size());
        }
    } else if (w->mode == M_SIDE) {
        DrawView(w, mem, isA ? w->dibA : w->dibB, pw, ph);
        DrawLabel(w, mem, isA ? L"Eredeti" : L"Feldolgozott", S(8), S(8), false);
    } else if (w->mode == M_SPLIT && isA) {
        int lx = (int)(w->split * pw);
        HRGN r1 = CreateRectRgn(0, 0, lx, ph), r2 = CreateRectRgn(lx, 0, pw, ph);
        SelectClipRgn(mem, r1);
        DrawView(w, mem, w->dibA, pw, ph);
        SelectClipRgn(mem, r2);
        DrawView(w, mem, w->dibB, pw, ph);
        SelectClipRgn(mem, nullptr);
        DeleteObject(r1);
        DeleteObject(r2);
        HPEN pen = CreatePen(PS_SOLID, S(2), RGB(255, 255, 255));
        HGDIOBJ op = SelectObject(mem, pen);
        MoveToEx(mem, lx, 0, nullptr);
        LineTo(mem, lx, ph);
        HGDIOBJ obr = SelectObject(mem, GetStockObject(WHITE_BRUSH));
        int r = S(10), cy = ph / 2;
        Ellipse(mem, lx - r, cy - r, lx + r, cy + r);
        SelectObject(mem, GetStockObject(DC_BRUSH));
        SetDCBrushColor(mem, RGB(90, 90, 90));
        SelectObject(mem, GetStockObject(NULL_PEN));
        POINT lt[3] = {{lx - S(2), cy - S(5)}, {lx - S(2), cy + S(5)}, {lx - S(7), cy}};
        POINT rt[3] = {{lx + S(2), cy - S(5)}, {lx + S(2), cy + S(5)}, {lx + S(7), cy}};
        Polygon(mem, lt, 3);
        Polygon(mem, rt, 3);
        SelectObject(mem, obr);
        SelectObject(mem, op);
        DeleteObject(pen);
        DrawLabel(w, mem, L"Eredeti", S(8), S(8), false);
        DrawLabel(w, mem, L"Feldolgozott", pw - S(8), S(8), true);
    } else if (w->mode == M_DIFF && isA) {
        MakeDiff(w);
        DrawView(w, mem, w->dibDiff, pw, ph);
        DrawLabel(w, mem, L"Különbség ×10 (világos = ahol a tömörítés változtatott)", S(8), S(8), false);
    }
    BitBlt(hdc, 0, 0, pw, ph, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bb);
    DeleteDC(mem);
}

void PaintHeader(CompareWin* w, HDC hdc) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    int W = rc.right;
    RECT hr{0, 0, W, w->headerH};
    FillRect(hdc, &hr, w->brBar);
    RECT br{0, w->headerH, W, w->headerH + w->barH};
    FillRect(hdc, &br, w->brFace);
    SetBkMode(hdc, TRANSPARENT);
    int midW = S(230);
    int colW = (W - midW) / 2;
    auto card = [&](int x, const wchar_t* title, COLORREF col, const std::wstring& name, const std::wstring& meta) {
        int cw = colW - S(24);
        SelectObject(hdc, w->fTitle);
        SetTextColor(hdc, col);
        RECT r{x, S(8), x + cw, S(26)};
        DrawTextW(hdc, title, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, w->fName);
        SetTextColor(hdc, RGB(255, 255, 255));
        r = {x, S(26), x + cw, S(48)};
        DrawTextW(hdc, name.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, g_font);
        SetTextColor(hdc, RGB(187, 187, 187));
        r = {x, S(49), x + cw, S(68)};
        DrawTextW(hdc, meta.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    };
    card(S(16), L"EREDETI", RGB(58, 123, 213), w->nameA, w->metaA);
    card(colW + midW + S(8), L"FELDOLGOZOTT", RGB(224, 160, 48), w->nameB, w->metaB);
    SelectObject(hdc, w->fBig);
    SetTextColor(hdc, w->loaded ? w->bigColor : RGB(255, 255, 255));
    RECT r{colW, S(4), colW + midW, S(40)};
    DrawTextW(hdc, w->bigPct.c_str(), -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    SelectObject(hdc, g_font);
    SetTextColor(hdc, RGB(187, 187, 187));
    r = {colW, S(40), colW + midW, S(56)};
    DrawTextW(hdc, w->small1.c_str(), -1, &r, DT_CENTER | DT_SINGLELINE);
    r = {colW, S(55), colW + midW, S(71)};
    DrawTextW(hdc, w->small2.c_str(), -1, &r, DT_CENTER | DT_SINGLELINE);
}

void UpdateStatus(CompareWin* w, int mx, int my) {
    if (!w->loaded) return;
    SIZE s = PaneSize(w);
    int ix = (int)std::floor(w->cx + (mx - s.cx / 2.0) / w->zoom), iy = (int)std::floor(w->cy + (my - s.cy / 2.0) / w->zoom);
    if (ix < 0 || iy < 0 || ix >= w->ra.w || iy >= w->ra.h) return;
    const uint8_t* a = &w->ra.data[((size_t)iy * w->ra.w + ix) * 3];
    int bx = std::min(ix, w->rb.w - 1), by = std::min(iy, w->rb.h - 1);
    const uint8_t* b = &w->rb.data[((size_t)by * w->rb.w + bx) * 3];
    wchar_t t[256];
    swprintf(t, 256, L"  x=%d  y=%d   •   eredeti RGB(%d, %d, %d)   feldolgozott RGB(%d, %d, %d)   •   nagyítás %s", ix, iy, a[0], a[1], a[2],
             b[0], b[1], b[2], (FmtDec(w->zoom * 100, 0) + L"%").c_str());
    SetWindowTextW(w->status, t);
}

bool HandleKey(CompareWin* w, WPARAM key) {
    switch (key) {
        case 'F': Fit(w); return true;
        case '1': case VK_NUMPAD1: SetZoom(w, 1, nullptr); return true;
        case VK_ADD: case VK_OEM_PLUS: StepZoom(w, 1, nullptr); return true;
        case VK_SUBTRACT: case VK_OEM_MINUS: StepZoom(w, -1, nullptr); return true;
        case VK_SPACE: SetMode(w, (w->mode + 1) % 3); return true;
        case VK_ESCAPE: DestroyWindow(w->hwnd); return true;
    }
    return false;
}

bool NearSplit(CompareWin* w, int x) {
    return w->mode == M_SPLIT && std::abs(x - (int)(w->split * PaneSize(w).cx)) < S(10);
}

LRESULT CALLBACK PaneProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    CompareWin* w = From(GetParent(h));
    if (!w) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            PaintPane(w, h, dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (h == w->paneA && w->fit) Fit(w);
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(h);
            SetCapture(h);
            w->last = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (NearSplit(w, w->last.x)) w->draggingSplit = true; else w->dragging = true;
            return 0;
        case WM_LBUTTONUP:
            w->dragging = w->draggingSplit = false;
            ReleaseCapture();
            return 0;
        case WM_LBUTTONDBLCLK: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (w->fit) SetZoom(w, 1, &p); else Fit(w);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (GetFocus() != h && GetForegroundWindow() == w->hwnd) SetFocus(h);
            if (w->loaded) {
                if (w->draggingSplit) {
                    w->split = std::min(std::max((double)x / PaneSize(w).cx, 0.0), 1.0);
                    Redraw(w);
                } else if (w->dragging) {
                    w->cx -= (x - w->last.x) / w->zoom;
                    w->cy -= (y - w->last.y) / w->zoom;
                    w->fit = false;
                    w->last = {x, y};
                    Redraw(w);
                }
                UpdateStatus(w, x, y);
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(h, &p);
                SetCursor(LoadCursorW(nullptr, NearSplit(w, p.x) ? IDC_SIZEWE : IDC_SIZEALL));
                return TRUE;
            }
            break;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            HWND under = WindowFromPoint(p);
            ScreenToClient(under == w->paneA || under == w->paneB ? under : w->paneA, &p);
            StepZoom(w, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1, &p);
            return 0;
        }
        case WM_KEYDOWN:
            if (HandleKey(w, wp)) return 0;
            break;
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    CompareWin* w = From(h);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            ((CompareWin*)cs->lpCreateParams)->hwnd = h;
            break;
        }
        case WM_SIZE:
            if (w) Layout(w);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize = {S(780), S(480)};
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            if (w) PaintHeader(w, dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)w->brFace;
        }
        case WM_COMMAND: {
            if (!w) break;
            int id = LOWORD(wp);
            switch (id) {
                case ID_PICK_A: Pick(w, true); break;
                case ID_PICK_B: Pick(w, false); break;
                case ID_MODE0: case ID_MODE1: case ID_MODE2: SetMode(w, id - ID_MODE0); break;
                case ID_FIT: Fit(w); break;
                case ID_Z1: SetZoom(w, 1, nullptr); break;
                case ID_Z2: SetZoom(w, 2, nullptr); break;
                case ID_Z4: SetZoom(w, 4, nullptr); break;
                case ID_ZOUT: StepZoom(w, -1, nullptr); break;
                case ID_ZIN: StepZoom(w, 1, nullptr); break;
                default: return 0;
            }
            SetFocus(w->paneA);
            return 0;
        }
        case WM_KEYDOWN:
            if (w && HandleKey(w, wp)) return 0;
            break;
        case WM_APP_SSIM: {
            std::unique_ptr<double> v((double*)lp);
            if (w) AppendMeta(w, L"", *v);
            return 0;
        }
        case WM_NCDESTROY:
            if (w) {
                DeleteObject(w->fTitle); DeleteObject(w->fName); DeleteObject(w->fBig); DeleteObject(w->fLabel);
                DeleteObject(w->brBar); DeleteObject(w->brFace);
                delete w;
                SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            }
            return DefWindowProcW(h, msg, wp, lp);
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void RegisterClasses() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_inst;
    wc.hIcon = AppIcon(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = AppIcon(GetSystemMetrics(SM_CXSMICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    WNDCLASSEXW pc{sizeof pc};
    pc.style = CS_DBLCLKS;
    pc.lpfnWndProc = PaneProc;
    pc.hInstance = g_inst;
    pc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
    pc.lpszClassName = kPaneClass;
    RegisterClassExW(&pc);
}

}  // namespace

HWND CreateCompare(HWND owner, const std::wstring& a, const std::wstring& b, bool hasInfo, const std::wstring& enc, double ssim) {
    RegisterClasses();
    auto* w = new CompareWin();
    w->hasInfo = hasInfo;
    w->infoEnc = enc;
    w->infoSsim = ssim;
    w->headerH = S(76);
    w->barH = S(36);
    w->statusH = S(22);
    w->fTitle = MakeFont(8, true);
    w->fName = MakeFont(10, false);
    w->fBig = MakeFont(19, true);
    w->fLabel = MakeFont(9, true);
    w->brBar = CreateSolidBrush(kBar);
    w->brFace = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    int W = S(1300), H = S(820);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    W = std::min(W, (int)(wa.right - wa.left));
    H = std::min(H, (int)(wa.bottom - wa.top));
    HWND h = CreateWindowExW(0, kClass, L"Összehasonlítás", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, wa.left + (wa.right - wa.left - W) / 2,
                             wa.top + (wa.bottom - wa.top - H) / 2, W, H, owner, nullptr, g_inst, w);
    auto btn = [&](const wchar_t* t, int id) { HWND c = Ctl(h, L"BUTTON", t, WS_TABSTOP | BS_PUSHBUTTON, id); w->toolbar.push_back(c); return c; };
    btn(L"Eredeti…", ID_PICK_A);
    btn(L"Feldolgozott…", ID_PICK_B);
    w->toolbar.push_back(Ctl(h, L"STATIC", L"Nézet:", 0, ID_LBLVIEW));
    const wchar_t* names[3] = {L"Egymás mellett", L"Osztott", L"Különbség"};
    for (int i = 0; i < 3; i++) {
        w->modeBtn[i] = Ctl(h, L"BUTTON", names[i], BS_AUTORADIOBUTTON | (i == 0 ? WS_GROUP : 0), ID_MODE0 + i);
        w->toolbar.push_back(w->modeBtn[i]);
    }
    SendMessageW(w->modeBtn[0], BM_SETCHECK, BST_CHECKED, 0);
    btn(L"Illesztés", ID_FIT);
    btn(L"1:1", ID_Z1);
    btn(L"2×", ID_Z2);
    btn(L"4×", ID_Z4);
    btn(L"−", ID_ZOUT);
    btn(L"+", ID_ZIN);
    w->zoomLbl = Ctl(h, L"STATIC", L"100%", 0, ID_ZLBL);
    w->toolbar.push_back(w->zoomLbl);
    w->status = Ctl(h, L"STATIC", L"  Görgő: nagyítás  •  Húzás: mozgatás  •  Dupla katt.: illesztés/1:1  •  Billentyűk: F illesztés, 1 = 100%, +/− nagyítás, Szóköz: nézetváltás",
                    SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, ID_STATUS);
    w->paneA = CreateWindowExW(0, kPaneClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, h, (HMENU)ID_PANE_A, g_inst, nullptr);
    w->paneB = CreateWindowExW(0, kPaneClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, (HMENU)ID_PANE_B, g_inst, nullptr);
    Layout(w);
    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    if (!a.empty() && !b.empty()) Load2(w, a, b);
    SetFocus(w->paneA);
    return h;
}

void ShowCompare(HWND owner, const std::wstring& a, const std::wstring& b, bool hasInfo, const std::wstring& enc, double ssim) {
    CreateCompare(owner, a, b, hasInfo, enc, ssim);
}

// fejlesztői képernyőkép-módhoz  EN: for the developer screenshot mode
void CompareSetMode(HWND h, int m) {
    if (CompareWin* w = From(h)) SetMode(w, m);
}

}  // namespace psc::ui
