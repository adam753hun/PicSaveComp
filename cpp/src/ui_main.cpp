// Főablak: lista, beállítások, kötegelt feldolgozás háttérszálakon.
// EN: Main window: list, settings, batch processing on background threads.
#include "ui.h"
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <set>
#include <thread>

namespace psc::ui {

namespace {

enum {
    ID_ADDFILES = 101, ID_ADDFOLDER, ID_CLEAR, ID_RECURSIVE, ID_COMPARE, ID_HELP, ID_ABOUT, ID_EXIT, ID_COMPARE_ANY,
    ID_RB_FOLDER, ID_RB_INPLACE, ID_OUTEDIT, ID_BROWSE, ID_PRESET, ID_SSIM, ID_P1, ID_ENCODER,
    ID_META, ID_TIME, ID_PROG, ID_WORKERS, ID_WORKERS_UD, ID_LIST, ID_PROGRESS, ID_START, ID_STOP, ID_SUMMARY,
    ID_GRP_OUT, ID_GRP_SET, ID_LBL
};

constexpr UINT WM_APP_BEGIN = WM_APP + 1, WM_APP_DONE = WM_APP + 2, WM_APP_SKIP = WM_APP + 3, WM_APP_FINISHED = WM_APP + 4;
const wchar_t* const kCustom = L"Egyéni";

struct Item {
    std::wstring src, rel;
    int64_t size = 0;
    bool hasResult = false;
    Result res;
};

struct Main {
    HWND hwnd = nullptr;
    HWND addFiles, addFolder, clear, recursive, compare, help, about;
    HWND grpOut, rbFolder, rbInplace, outEdit, browse;
    HWND grpSet, lblPreset, preset, lblSsim, ssim, lblP1, p1, lblEnc, encoder, meta, time, prog, lblWorkers, workers, workersUd, hint;
    HWND list, progress, start, stop, summary;
    std::vector<Item> items;
    std::atomic<bool> cancel{false};
    bool running = false;
    ULONGLONG t0 = 0;
    bool hasJpegli = false;
    int progressVal = 0, progressMax = 0;
};
Main* g = nullptr;

void SetSub(int row, int col, const std::wstring& s) {
    LVITEMW it{};
    it.iSubItem = col;
    it.pszText = const_cast<wchar_t*>(s.c_str());
    SendMessageW(g->list, LVM_SETITEMTEXTW, row, (LPARAM)&it);
}

void SetSummary(const std::wstring& s) { SetWindowTextW(g->summary, s.c_str()); }

void ApplyPreset() {
    int sel = (int)SendMessageW(g->preset, CB_GETCURSEL, 0, 0);
    bool custom = sel == 3;
    EnableWindow(g->ssim, custom);
    EnableWindow(g->p1, custom);
    if (!custom && sel >= 0) {
        SetWindowTextW(g->ssim, FmtDec(kPresets[sel].ssim, 3).c_str());
        SetWindowTextW(g->p1, FmtDec(kPresets[sel].p1, 3).c_str());
    }
}

void Layout() {
    RECT rc;
    GetClientRect(g->hwnd, &rc);
    const int W = rc.right, H = rc.bottom, m = S(8), bh = S(26), gap = S(6);
    auto bw = [](HWND h) { return TextW(GetText(h)) + S(26); };
    auto cw = [](HWND h) { return TextW(GetText(h)) + S(24); };
    int y = m, x = m;
    for (HWND b : {g->addFiles, g->addFolder, g->clear}) { Move(b, x, y, bw(b), bh); x += bw(b) + gap; }
    Move(g->recursive, x + S(6), y + S(3), cw(g->recursive), S(20));
    x = W - m;
    for (HWND b : {g->about, g->help, g->compare}) { int w = bw(b); x -= w; Move(b, x, y, w, bh); x -= gap; }
    y += bh + S(8);

    // Kimenet  EN: Output
    int gh = S(78);
    Move(g->grpOut, m, y, W - 2 * m, gh);
    int iy = y + S(20);
    int rbw = cw(g->rbFolder);
    Move(g->rbFolder, m + S(12), iy + S(3), rbw, S(20));
    int brw = bw(g->browse);
    Move(g->browse, W - m - S(12) - brw, iy, brw, bh);
    Move(g->outEdit, m + S(12) + rbw + S(4), iy + S(2), W - m - S(12) - brw - S(6) - (m + S(12) + rbw + S(4)), S(23));
    Move(g->rbInplace, m + S(12), iy + S(30), cw(g->rbInplace), S(20));
    y += gh + gap;

    // Beállítások  EN: Settings
    gh = S(84);
    Move(g->grpSet, m, y, W - 2 * m, gh);
    iy = y + S(22);
    x = m + S(12);
    auto lbl = [&](HWND h) { int w = TextW(GetText(h)) + S(4); Move(h, x, iy + S(4), w, S(18)); x += w + S(4); };
    lbl(g->lblPreset);
    Move(g->preset, x, iy, S(96), S(200)); x += S(96) + S(16);
    lbl(g->lblSsim);
    Move(g->ssim, x, iy + S(1), S(58), S(23)); x += S(58) + S(16);
    lbl(g->lblP1);
    Move(g->p1, x, iy + S(1), S(58), S(23)); x += S(58) + S(16);
    lbl(g->lblEnc);
    Move(g->encoder, x, iy, std::max(S(150), std::min(S(280), W - m - S(12) - x)), S(200));
    iy += S(30);
    x = m + S(12);
    for (HWND c : {g->meta, g->time, g->prog}) { Move(c, x, iy + S(2), cw(c), S(20)); x += cw(c) + S(14); }
    lbl(g->lblWorkers);
    Move(g->workers, x, iy + S(1), S(44), S(23));
    SendMessageW(g->workersUd, UDM_SETBUDDY, (WPARAM)g->workers, 0);
    x += S(44) + S(20);
    Move(g->hint, x, iy + S(4), TextW(GetText(g->hint)) + S(4), S(18));
    y += gh + gap;

    // alsó sávok  EN: bottom bars
    int sumH = S(20);
    int sy = H - m - sumH;
    Move(g->summary, m, sy, W - 2 * m, sumH);
    int py = sy - gap - bh;
    int sw = S(100);
    Move(g->stop, W - m - sw, py, sw, bh);
    Move(g->start, W - m - 2 * sw - gap, py, sw, bh);
    Move(g->progress, m, py + S(3), W - m - 2 * sw - 2 * gap - m, bh - S(6));
    Move(g->list, m, y, W - 2 * m, py - gap - y);
}

void AddPaths(const std::vector<std::wstring>& paths) {
    if (g->running) return;
    std::set<std::wstring> known;
    auto key = [](std::wstring s) { CharLowerBuffW(&s[0], (DWORD)s.size()); return s; };
    for (auto& it : g->items) known.insert(key(it.src));
    bool rec = SendMessageW(g->recursive, BM_GETCHECK, 0, 0) == BST_CHECKED;
    int added = 0;
    SendMessageW(g->list, WM_SETREDRAW, FALSE, 0);
    for (const Job& j : FindJpegs(paths, rec)) {
        if (!known.insert(key(j.src)).second) continue;
        Item it;
        it.src = j.src;
        it.rel = j.rel;
        it.size = FileSize(j.src);
        int row = (int)g->items.size();
        LVITEMW lv{};
        lv.mask = LVIF_TEXT;
        lv.iItem = row;
        lv.pszText = const_cast<wchar_t*>(it.rel.c_str());
        SendMessageW(g->list, LVM_INSERTITEMW, 0, (LPARAM)&lv);
        g->items.push_back(it);
        SetSub(row, 1, FmtSize(it.size));
        SetSub(row, 6, L"Vár");
        added++;
    }
    SendMessageW(g->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g->list, nullptr, TRUE);
    if (GetWindowTextLengthW(g->outEdit) == 0 && !paths.empty()) {
        std::wstring first = DirExists(paths[0]) ? paths[0] : DirName(paths[0]);
        while (!first.empty() && first.back() == L'\\') first.pop_back();
        SetWindowTextW(g->outEdit, (first + L"_comp").c_str());
    }
    SetSummary(std::to_wstring(g->items.size()) + L" fájl a listán (+" + std::to_wstring(added) + L").");
}

void ClearList() {
    if (g->running) return;
    g->items.clear();
    SendMessageW(g->list, LVM_DELETEALLITEMS, 0, 0);
    SetSummary(L"A lista üres.");
}

Settings CurrentSettings() {
    Settings st;
    st.ssimMin = ParseDec(GetText(g->ssim), 0.985);
    st.p1Min = ParseDec(GetText(g->p1), 0.950);
    st.progressive = SendMessageW(g->prog, BM_GETCHECK, 0, 0) == BST_CHECKED;
    st.keepMeta = SendMessageW(g->meta, BM_GETCHECK, 0, 0) == BST_CHECKED;
    st.keepTime = SendMessageW(g->time, BM_GETCHECK, 0, 0) == BST_CHECKED;
    int e = (int)SendMessageW(g->encoder, CB_GETCURSEL, 0, 0);
    st.encoder = e == 1 ? ENC_JPEGLI : e == 2 ? ENC_AUTO : ENC_QTUNE;
    return st;
}

void Step() {
    if (g->progressVal < g->progressMax) g->progressVal++;
    SendMessageW(g->progress, PBM_SETPOS, g->progressVal, 0);
}

void UpdateSummary(bool final) {
    int64_t o = 0, n = 0;
    int cnt = 0, errs = 0;
    for (auto& it : g->items) {
        if (!it.hasResult) continue;
        if (it.res.status == ST_OK || it.res.status == ST_KEPT) { o += it.res.orig; n += it.res.neu; cnt++; }
        if (it.res.status == ST_ERROR) errs++;
    }
    if (cnt == 0) { if (final) SetSummary(L"Kész."); return; }
    double secs = (GetTickCount64() - g->t0) / 1000.0;
    std::wstring s = std::to_wstring(cnt) + L" kép: " + FmtSize(o) + L" → " + FmtSize(n) + L"  |  megtakarítás: " + FmtSize(o - n) +
                     L" (" + FmtPct(1.0 - (double)n / o) + L")  |  " + FmtDec(secs, 0) + L" mp";
    if (errs) s += L"  |  " + std::to_wstring(errs) + L" hiba";
    SetSummary((final ? L"Kész. " : L"") + s);
}

void Start() {
    if (g->running) return;
    std::vector<int> todo;
    for (int i = 0; i < (int)g->items.size(); i++) {
        auto& it = g->items[i];
        if (!it.hasResult || it.res.status == ST_ERROR || it.res.status == ST_SKIPPED) todo.push_back(i);
    }
    if (todo.empty()) { MessageBoxW(g->hwnd, L"Nincs feldolgozandó fájl.", kAppName, MB_OK); return; }
    bool inplace = SendMessageW(g->rbInplace, BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring outDir = GetText(g->outEdit);
    while (!outDir.empty() && outDir.back() == L' ') outDir.pop_back();
    if (inplace) {
        std::wstring q = std::to_wstring(todo.size()) + L" eredeti fájl felülíródik a tömörített változattal.\nEz nem vonható vissza. Folytatod?";
        if (MessageBoxW(g->hwnd, q.c_str(), kAppName, MB_YESNO | MB_ICONWARNING) != IDYES) return;
    } else if (outDir.empty()) {
        MessageBoxW(g->hwnd, L"Adj meg kimeneti mappát.", kAppName, MB_OK);
        return;
    }
    Settings st = CurrentSettings();
    for (int i : todo) SetSub(i, 6, L"Sorban áll");
    g->running = true;
    EnableWindow(g->start, FALSE);
    EnableWindow(g->stop, TRUE);
    g->progressVal = 0;
    g->progressMax = (int)todo.size();
    SendMessageW(g->progress, PBM_SETRANGE32, 0, g->progressMax);
    SendMessageW(g->progress, PBM_SETPOS, 0, 0);
    g->t0 = GetTickCount64();
    g->cancel = false;
    struct Task { int idx; std::wstring src, dst; };
    std::vector<Task> tasks;
    for (int i : todo) tasks.push_back({i, g->items[i].src, inplace ? g->items[i].src : JoinPath(outDir, g->items[i].rel)});
    int workers = std::max(1, (int)GetDlgItemInt(g->hwnd, ID_WORKERS, nullptr, FALSE));
    HWND hwnd = g->hwnd;
    std::atomic<bool>* cancel = &g->cancel;
    std::thread([tasks, workers, st, hwnd, cancel] {
        int W = std::max(1, std::min(workers, (int)tasks.size()));
        int inner = std::max(1, HardwareThreads() / W);
        std::atomic<int> next{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < W; t++)
            ts.emplace_back([&] {
                g_innerThreads = inner;
                int j;
                while ((j = next.fetch_add(1)) < (int)tasks.size()) {
                    const Task& tk = tasks[j];
                    if (cancel->load()) { PostMessageW(hwnd, WM_APP_SKIP, tk.idx, 0); continue; }
                    PostMessageW(hwnd, WM_APP_BEGIN, tk.idx, 0);
                    auto* r = new Result(CompressFile(tk.src, tk.dst, st, cancel));
                    if (!PostMessageW(hwnd, WM_APP_DONE, tk.idx, (LPARAM)r)) delete r;
                }
            });
        for (auto& t : ts) t.join();
        PostMessageW(hwnd, WM_APP_FINISHED, 0, 0);
    }).detach();
}

void Done(int idx, Result* r) {
    if (idx < 0 || idx >= (int)g->items.size()) { delete r; return; }
    Item& it = g->items[idx];
    it.res = *r;
    it.hasResult = true;
    delete r;
    const Result& x = it.res;
    SetSub(idx, 1, FmtSize(x.orig));
    if (x.status == ST_OK || x.status == ST_KEPT) {
        SetSub(idx, 2, FmtSize(x.neu));
        SetSub(idx, 3, FmtPct(x.Saving()));
    }
    if (x.status == ST_OK) {
        SetSub(idx, 4, FmtDec(x.ssim, 4) + L" / " + FmtDec(x.p1, 3));
        SetSub(idx, 5, EncoderName(x.used));
    }
    std::wstring txt = x.status == ST_OK ? L"Kész" : x.status == ST_KEPT ? L"Eredeti marad" : x.status == ST_SKIPPED ? L"Kihagyva" : L"Hiba";
    if (x.status != ST_OK && !x.msg.empty()) txt += L" – " + x.msg;
    SetSub(idx, 6, txt);
    Step();
    UpdateSummary(false);
}

void CompareSelected() {
    int sel = (int)SendMessageW(g->list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    if (sel < 0) {
        MessageBoxW(g->hwnd, L"Jelölj ki egy feldolgozott sort a listában,\nvagy használd az Eszközök → Két tetszőleges kép összehasonlítása menüt.", kAppName, MB_OK);
        return;
    }
    Item& it = g->items[sel];
    if (!it.hasResult || it.res.status != ST_OK) { MessageBoxW(g->hwnd, L"Ehhez a sorhoz még nincs tömörített kép.", kAppName, MB_OK); return; }
    if (PathsEqual(it.src, it.res.dst)) { MessageBoxW(g->hwnd, L"A fájl helyben felül lett írva, nincs mihez hasonlítani.", kAppName, MB_OK); return; }
    ShowCompare(g->hwnd, it.src, it.res.dst, true, EncoderName(it.res.used), it.res.ssim);
}

void Build(HWND hwnd) {
    g->hwnd = hwnd;
    HMENU bar = CreateMenu(), mFile = CreatePopupMenu(), mTools = CreatePopupMenu(), mHelp = CreatePopupMenu();
    AppendMenuW(mFile, MF_STRING, ID_ADDFILES, L"Fájlok hozzáadása…\tCtrl+O");
    AppendMenuW(mFile, MF_STRING, ID_ADDFOLDER, L"Mappa hozzáadása…");
    AppendMenuW(mFile, MF_STRING, ID_CLEAR, L"Lista törlése");
    AppendMenuW(mFile, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mFile, MF_STRING, ID_EXIT, L"Kilépés");
    AppendMenuW(mTools, MF_STRING, ID_COMPARE, L"Kijelölt kép összehasonlítása");
    AppendMenuW(mTools, MF_STRING, ID_COMPARE_ANY, L"Két tetszőleges kép összehasonlítása…");
    AppendMenuW(mHelp, MF_STRING, ID_HELP, L"Segítség\tF1");
    AppendMenuW(mHelp, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mHelp, MF_STRING, ID_ABOUT, L"Névjegy");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)mFile, L"Fájl");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)mTools, L"Eszközök");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)mHelp, L"Súgó");
    SetMenu(hwnd, bar);

    const DWORD btn = WS_TABSTOP | BS_PUSHBUTTON, chk = WS_TABSTOP | BS_AUTOCHECKBOX;
    // a csoportkeretek kerülnek legalulra (először létrehozva)
    // EN: the group boxes go to the bottom of the z-order (created first)
    g->grpOut = Ctl(hwnd, L"BUTTON", L"Kimenet", BS_GROUPBOX, ID_GRP_OUT);
    g->grpSet = Ctl(hwnd, L"BUTTON", L"Beállítások", BS_GROUPBOX, ID_GRP_SET);
    g->addFiles = Ctl(hwnd, L"BUTTON", L"Fájlok hozzáadása…", btn, ID_ADDFILES);
    g->addFolder = Ctl(hwnd, L"BUTTON", L"Mappa hozzáadása…", btn, ID_ADDFOLDER);
    g->clear = Ctl(hwnd, L"BUTTON", L"Lista törlése", btn, ID_CLEAR);
    g->recursive = Ctl(hwnd, L"BUTTON", L"Almappákkal együtt", chk, ID_RECURSIVE);
    SendMessageW(g->recursive, BM_SETCHECK, BST_CHECKED, 0);
    g->compare = Ctl(hwnd, L"BUTTON", L"Összehasonlítás", btn, ID_COMPARE);
    g->help = Ctl(hwnd, L"BUTTON", L"Súgó", btn, ID_HELP);
    g->about = Ctl(hwnd, L"BUTTON", L"Névjegy", btn, ID_ABOUT);

    g->rbFolder = Ctl(hwnd, L"BUTTON", L"Külön mappába:", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, ID_RB_FOLDER);
    g->outEdit = Ctl(hwnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_OUTEDIT, WS_EX_CLIENTEDGE);
    g->browse = Ctl(hwnd, L"BUTTON", L"Tallózás…", btn, ID_BROWSE);
    g->rbInplace = Ctl(hwnd, L"BUTTON", L"Eredeti fájlok felülírása", WS_TABSTOP | BS_AUTORADIOBUTTON, ID_RB_INPLACE);
    SendMessageW(g->rbFolder, BM_SETCHECK, BST_CHECKED, 0);

    g->lblPreset = Ctl(hwnd, L"STATIC", L"Erősség:", WS_GROUP, ID_LBL);
    g->preset = Ctl(hwnd, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, ID_PRESET);
    for (const Preset& p : kPresets) SendMessageW(g->preset, CB_ADDSTRING, 0, (LPARAM)p.name);
    SendMessageW(g->preset, CB_ADDSTRING, 0, (LPARAM)kCustom);
    SendMessageW(g->preset, CB_SETCURSEL, 1, 0);
    g->lblSsim = Ctl(hwnd, L"STATIC", L"SSIM min.:", 0, ID_LBL);
    g->ssim = Ctl(hwnd, L"EDIT", L"", WS_TABSTOP, ID_SSIM, WS_EX_CLIENTEDGE);
    g->lblP1 = Ctl(hwnd, L"STATIC", L"Legrosszabb 1% csempe min.:", 0, ID_LBL);
    g->p1 = Ctl(hwnd, L"EDIT", L"", WS_TABSTOP, ID_P1, WS_EX_CLIENTEDGE);
    g->lblEnc = Ctl(hwnd, L"STATIC", L"Kódoló:", 0, ID_LBL);
    g->encoder = Ctl(hwnd, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, ID_ENCODER);
    SendMessageW(g->encoder, CB_ADDSTRING, 0, (LPARAM)L"Q-Tune (saját)");
    g->hasJpegli = !FindCjpegli().empty();
    if (g->hasJpegli) {
        SendMessageW(g->encoder, CB_ADDSTRING, 0, (LPARAM)L"jpegli (cjpegli.exe)");
        SendMessageW(g->encoder, CB_ADDSTRING, 0, (LPARAM)L"Automatikus (Q-Tune + jpegli, a kisebb)");
    }
    SendMessageW(g->encoder, CB_SETCURSEL, g->hasJpegli ? 2 : 0, 0);
    g->meta = Ctl(hwnd, L"BUTTON", L"Metaadatok megőrzése (EXIF, ICC, XMP)", chk, ID_META);
    g->time = Ctl(hwnd, L"BUTTON", L"Dátum megőrzése", chk, ID_TIME);
    g->prog = Ctl(hwnd, L"BUTTON", L"Progresszív JPEG", chk, ID_PROG);
    for (HWND c : {g->meta, g->time, g->prog}) SendMessageW(c, BM_SETCHECK, BST_CHECKED, 0);
    g->lblWorkers = Ctl(hwnd, L"STATIC", L"Párhuzamos szálak:", 0, ID_LBL);
    g->workers = Ctl(hwnd, L"EDIT", L"", WS_TABSTOP | ES_NUMBER, ID_WORKERS, WS_EX_CLIENTEDGE);
    g->workersUd = Ctl(hwnd, UPDOWN_CLASSW, L"", UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS, ID_WORKERS_UD);
    SendMessageW(g->workersUd, UDM_SETBUDDY, (WPARAM)g->workers, 0);
    SendMessageW(g->workersUd, UDM_SETRANGE32, 1, HardwareThreads());
    SendMessageW(g->workersUd, UDM_SETPOS32, 0, std::max(1, HardwareThreads() - 1));
    g->hint = Ctl(hwnd, L"STATIC", g->hasJpegli ? L"" : L"(jpegli-hez: bin\\cjpegli.exe)", 0, ID_LBL);

    g->list = Ctl(hwnd, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL, ID_LIST, WS_EX_CLIENTEDGE);
    SetWindowTheme(g->list, L"Explorer", nullptr);
    SendMessageW(g->list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    struct Col { const wchar_t* t; int w; int fmt; } cols[] = {
        {L"Fájl", 400, LVCFMT_LEFT}, {L"Eredeti", 80, LVCFMT_RIGHT}, {L"Új", 80, LVCFMT_RIGHT}, {L"Megtakarítás", 95, LVCFMT_RIGHT},
        {L"SSIM / p1", 110, LVCFMT_RIGHT}, {L"Kódoló", 70, LVCFMT_LEFT}, {L"Állapot", 200, LVCFMT_LEFT}};
    for (int i = 0; i < 7; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        c.pszText = const_cast<wchar_t*>(cols[i].t);
        c.cx = S(cols[i].w);
        c.fmt = cols[i].fmt;
        SendMessageW(g->list, LVM_INSERTCOLUMNW, i, (LPARAM)&c);
    }
    g->progress = Ctl(hwnd, PROGRESS_CLASSW, L"", 0, ID_PROGRESS);
    g->start = Ctl(hwnd, L"BUTTON", L"Indítás", btn, ID_START);
    g->stop = Ctl(hwnd, L"BUTTON", L"Leállítás", btn, ID_STOP);
    EnableWindow(g->stop, FALSE);
    g->summary = Ctl(hwnd, L"STATIC", L"Adj hozzá JPEG fájlokat vagy mappát (behúzással is). Dupla kattintás egy kész sorra: összehasonlítás.",
                     SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS, ID_SUMMARY);
    ApplyPreset();
    DragAcceptFiles(hwnd, TRUE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            Build(hwnd);
            return 0;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize = {S(900), S(540)};
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            if ((HWND)lp == g->hint) SetTextColor(dc, RGB(128, 128, 128));
            SetBkMode(dc, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        case WM_DROPFILES: {
            HDROP d = (HDROP)wp;
            UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> paths;
            for (UINT i = 0; i < n; i++) {
                wchar_t b[MAX_PATH * 4];
                DragQueryFileW(d, i, b, (UINT)std::size(b));
                paths.push_back(b);
            }
            DragFinish(d);
            AddPaths(paths);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp), code = HIWORD(wp);
            switch (id) {
                case ID_ADDFILES: { auto f = PickFiles(hwnd, true, false, L"JPEG fájlok"); if (!f.empty()) AddPaths(f); break; }
                case ID_ADDFOLDER: { auto d = PickFolder(hwnd, L"Mappa kiválasztása"); if (!d.empty()) AddPaths({d}); break; }
                case ID_CLEAR: ClearList(); break;
                case ID_EXIT: SendMessageW(hwnd, WM_CLOSE, 0, 0); break;
                case ID_COMPARE: CompareSelected(); break;
                case ID_COMPARE_ANY: ShowCompare(hwnd, L"", L"", false, L"", 0); break;
                case ID_HELP: ShowHelp(hwnd); break;
                case ID_ABOUT: ShowAbout(hwnd); break;
                case ID_BROWSE: { auto d = PickFolder(hwnd, L"Kimeneti mappa"); if (!d.empty()) SetWindowTextW(g->outEdit, d.c_str()); break; }
                case ID_RB_FOLDER:
                case ID_RB_INPLACE: {
                    bool f = SendMessageW(g->rbFolder, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    EnableWindow(g->outEdit, f);
                    EnableWindow(g->browse, f);
                    break;
                }
                case ID_PRESET: if (code == CBN_SELCHANGE) ApplyPreset(); break;
                case ID_START: Start(); break;
                case ID_STOP:
                    g->cancel = true;
                    EnableWindow(g->stop, FALSE);
                    SetSummary(L"Leállítás… (a már futó képek még befejeződnek)");
                    break;
            }
            return 0;
        }
        case WM_NOTIFY: {
            auto* nh = (NMHDR*)lp;
            if (nh->idFrom == ID_LIST) {
                if (nh->code == NM_DBLCLK) { CompareSelected(); return 0; }
                if (nh->code == NM_CUSTOMDRAW) {
                    auto* cd = (NMLVCUSTOMDRAW*)lp;
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                        size_t i = cd->nmcd.dwItemSpec;
                        if (i < g->items.size() && g->items[i].hasResult) {
                            int s = g->items[i].res.status;
                            if (s == ST_ERROR) cd->clrText = RGB(176, 0, 32);
                            else if (s == ST_KEPT) cd->clrText = RGB(128, 128, 128);
                        }
                        return CDRF_NEWFONT;
                    }
                }
            }
            return 0;
        }
        case WM_APP_BEGIN:
            if ((size_t)wp < g->items.size()) SetSub((int)wp, 6, L"Feldolgozás…");
            return 0;
        case WM_APP_SKIP:
            if ((size_t)wp < g->items.size()) SetSub((int)wp, 6, L"Kihagyva");
            Step();
            return 0;
        case WM_APP_DONE:
            Done((int)wp, (Result*)lp);
            return 0;
        case WM_APP_FINISHED:
            g->running = false;
            EnableWindow(g->start, TRUE);
            EnableWindow(g->stop, FALSE);
            UpdateSummary(true);
            return 0;
        case WM_CLOSE:
            g->cancel = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

std::vector<HWND> g_nav;

}  // namespace

void RegisterNavWindow(HWND h, bool add) {
    if (add) g_nav.push_back(h);
    else g_nav.erase(std::remove(g_nav.begin(), g_nav.end(), h), g_nav.end());
}

HWND CreateMainWindow() {
    static Main m;
    g = &m;
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_inst;
    wc.hIcon = AppIcon(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = AppIcon(GetSystemMetrics(SM_CXSMICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"PicSaveCompMain";
    RegisterClassExW(&wc);
    std::wstring title = std::wstring(kAppName) + L" " + kVersion + L" – JPEG újratömörítő";
    int w = S(1120), h = S(720);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2, w, h,
                                nullptr, nullptr, g_inst, nullptr);
    RegisterNavWindow(hwnd, true);
    return hwnd;
}

#ifdef PSC_UISHOT
void DebugAddAndStart(const std::vector<std::wstring>& paths, const std::wstring& out) {
    AddPaths(paths);
    SetWindowTextW(g->outEdit, out.c_str());
    Start();
}
bool DebugRunning() { return g->running; }
void DebugSelectFirst() {
    LVITEMW it{};
    it.stateMask = it.state = LVIS_SELECTED | LVIS_FOCUSED;
    SendMessageW(g->list, LVM_SETITEMSTATE, 0, (LPARAM)&it);
}
#endif

int RunGui() {
    HWND hwnd = CreateMainWindow();
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);
    ACCEL acc[] = {{FCONTROL | FVIRTKEY, 'O', ID_ADDFILES}, {FVIRTKEY, VK_F1, ID_HELP}};
    HACCEL hacc = CreateAcceleratorTableW(acc, 2);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (HandleHelpKeys(msg)) continue;
        if (TranslateAcceleratorW(hwnd, hacc, &msg)) continue;
        HWND root = GetAncestor(msg.hwnd, GA_ROOT);
        if (root && std::find(g_nav.begin(), g_nav.end(), root) != g_nav.end() && IsDialogMessageW(root, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

}  // namespace psc::ui
