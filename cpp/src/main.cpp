// Belépési pont: grafikus felület, vagy parancssoros mód (--batch / --bench / --ssim).
// EN: Entry point: graphical interface, or command-line mode (--batch / --bench / --ssim).
#include "ui.h"
#include <objbase.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <thread>

using namespace psc;

#ifdef PSC_UISHOT
int UiShot(const std::vector<std::wstring>& a);
#endif

namespace {

void Print(const std::wstring& s) {
    std::wstring t = s + L"\r\n";
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (h && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
        DWORD w;
        WriteConsoleW(h, t.c_str(), (DWORD)t.size(), &w, nullptr);
        return;
    }
    if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) {
        std::string u = WToUtf8(t);
        DWORD w;
        WriteFile(h, u.data(), (DWORD)u.size(), &w, nullptr);
        return;
    }
    HANDLE con = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (con != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteConsoleW(con, t.c_str(), (DWORD)t.size(), &w, nullptr);
        CloseHandle(con);
    }
}

struct Args {
    std::vector<std::wstring> a;
    std::wstring Opt(const wchar_t* name, const wchar_t* def = nullptr) const {
        for (size_t i = 0; i + 1 < a.size(); i++)
            if (a[i] == name) return a[i + 1];
        return def ? def : L"";
    }
    bool Has(const wchar_t* name) const { return std::find(a.begin(), a.end(), name) != a.end(); }
    std::vector<std::wstring> Positional() const {
        static const wchar_t* withValue[] = {L"--out", L"--preset", L"--encoder", L"--workers", L"--log"};
        std::vector<std::wstring> r;
        for (size_t i = 1; i < a.size(); i++) {
            bool skip = false;
            for (auto w : withValue) if (a[i] == w) { skip = true; break; }
            if (skip) { i++; continue; }
            if (a[i].rfind(L"--", 0) == 0) continue;
            r.push_back(a[i]);
        }
        return r;
    }
};

Settings SettingsFromArgs(const Args& a) {
    Settings st = FromPreset(a.Opt(L"--preset", kDefaultPreset));
    std::wstring e = a.Opt(L"--encoder", L"auto");
    for (auto& c : e) c = (wchar_t)towlower(c);
    st.encoder = e == L"qtune" ? ENC_QTUNE : e == L"jpegli" ? ENC_JPEGLI : (FindCjpegli().empty() ? ENC_QTUNE : ENC_AUTO);
    return st;
}

int Workers(const Args& a) {
    int w = _wtoi(a.Opt(L"--workers", L"0").c_str());
    return w > 0 ? w : std::max(1, HardwareThreads() - 1);
}

// Feldolgozás W szálon; a belső párhuzamosság a maradék magokat kapja.
// EN: Processing on W threads; inner parallelism gets the remaining cores.
template <class F>
void RunPool(int count, int workers, F fn) {
    int W = std::max(1, std::min(workers, count));
    int inner = std::max(1, HardwareThreads() / W);
    std::atomic<int> next{0};
    std::vector<std::thread> ts;
    for (int t = 0; t < W; t++)
        ts.emplace_back([&] {
            g_innerThreads = inner;
            int i;
            while ((i = next.fetch_add(1)) < count) fn(i);
        });
    for (auto& t : ts) t.join();
}

void WriteLog(const std::wstring& path, const std::wstring& text) {
    if (path.empty()) return;
    std::string u = WToUtf8(text);
    WriteFileBytes(path, Bytes(u.begin(), u.end()));
}

std::wstring Pad(const std::wstring& s, int w, bool right = false) {
    if ((int)s.size() >= w) return s;
    std::wstring p(w - s.size(), L' ');
    return right ? p + s : s + p;
}

const wchar_t* StatusName(int s) {
    switch (s) {
        case ST_OK: return L"Ok";
        case ST_KEPT: return L"Kept";
        case ST_SKIPPED: return L"Skipped";
        default: return L"Error";
    }
}

// PicSaveComp.exe --batch BEMENET… --out MAPPA [--preset Normál] [--encoder auto|qtune|jpegli] [--workers N] [--log naplo.txt]
// EN: Command-line batch mode (arguments as above).
int Batch(const Args& a) {
    std::wstring out = a.Opt(L"--out");
    if (out.empty()) { Print(L"Hiányzik: --out MAPPA"); return 2; }
    Settings st = SettingsFromArgs(a);
    auto jobs = FindJpegs(a.Positional(), true);
    std::vector<Result> results(jobs.size());
    ULONGLONG t0 = GetTickCount64();
    RunPool((int)jobs.size(), Workers(a), [&](int i) {
        results[i] = CompressFile(jobs[i].src, JoinPath(out, jobs[i].rel), st, nullptr);
    });
    std::wstring text = std::wstring(kAppName) + L" " + kVersion + L" (" + kEdition + L") – " + std::to_wstring(jobs.size()) +
                        L" fájl, " + a.Opt(L"--preset", kDefaultPreset) + L", " + EncoderName(st.encoder) + L"\r\n";
    int64_t o = 0, n = 0;
    for (const Result& r : results) {
        if (r.status == ST_OK || r.status == ST_KEPT) { o += r.orig; n += r.neu; }
        text += Pad(StatusName(r.status), 8) + Pad(EncoderName(r.used), 8) + Pad(std::to_wstring(r.orig), 10, true) + L" -> " +
                Pad(std::to_wstring(r.neu), 10, true) + L"  " + Pad(FmtPct(r.Saving()), 6, true) + L"  " + r.src + L"  " + r.msg + L"\r\n";
    }
    double secs = (GetTickCount64() - t0) / 1000.0;
    text += L"Összesen: " + FmtSize(o) + L" -> " + FmtSize(n) + L"  (" + FmtPct(o > 0 ? 1.0 - (double)n / o : 0) +
            L" megtakarítás)  " + FmtDec(secs, 1) + L" mp";
    WriteLog(a.Opt(L"--log"), text + L"\r\n");
    Print(text);
    return 0;
}

void CollectAll(const std::wstring& dir, std::vector<std::wstring>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        std::wstring p = JoinPath(dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) CollectAll(p, out);
        else if (IsJpegPath(p)) out.push_back(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// Belső összemérés (fejlesztéshez): --bench NYERS_MAPPA ÖSSZEVETENDŐ_MAPPA [--preset] [--encoder] [--log]
// EN: Internal benchmark (development): --bench RAW_FOLDER REFERENCE_FOLDER [--preset] [--encoder] [--log]
int Bench(const Args& a) {
    auto pos = a.Positional();
    if (pos.size() < 2) { Print(L"--bench NYERS ÖSSZEVETENDŐ"); return 2; }
    std::wstring raw = FullPath(pos[0]), other = FullPath(pos[1]);
    while (raw.back() == L'\\') raw.pop_back();
    Settings st = SettingsFromArgs(a);
    std::vector<std::wstring> files;
    CollectAll(raw, files);
    struct Row { std::wstring grp; int64_t raw = 0, oth = 0, ours = 0; double s = 1, p1 = 1, os = 1, op1 = 1; bool valid = false; };
    std::vector<std::pair<std::wstring, std::wstring>> pairs;
    for (auto& f : files) {
        std::wstring m = JoinPath(other, f.substr(raw.size() + 1));
        if (FileExists(m)) pairs.push_back({f, m});
    }
    std::vector<Row> rows(pairs.size());
    ULONGLONG t0 = GetTickCount64();
    RunPool((int)pairs.size(), Workers(a), [&](int i) {
        Bytes data;
        if (!ReadFileBytes(pairs[i].first, data)) return;
        Outcome oc = CompressBytes(data, st, nullptr);
        bool good = oc.ok && oc.data.size() < data.size();
        Raster img, oth;
        if (!DecodeImage(data.data(), data.size(), true, img) || !LoadImageFile(pairs[i].second, oth)) return;
        SsimRef rf(Luma(img), img.w, img.h);
        Row& r = rows[i];
        rf.Compare(Luma(oth), r.os, r.op1);
        std::wstring rel = pairs[i].first.substr(raw.size() + 1);
        r.grp = rel.substr(0, rel.find(L'\\'));
        r.raw = (int64_t)data.size();
        r.oth = FileSize(pairs[i].second);
        r.ours = good ? (int64_t)oc.data.size() : r.raw;
        r.s = good ? oc.ssim : 1;
        r.p1 = good ? oc.p1 : 1;
        r.valid = true;
    });
    double secs = (GetTickCount64() - t0) / 1000.0;
    std::wstring t = std::to_wstring(pairs.size()) + L" pár, " + EncoderName(st.encoder) + L", SSIM>=" + FmtDec(st.ssimMin, 3) +
                     L" p1>=" + FmtDec(st.p1Min, 3) + L", " + FmtDec(secs, 0) + L" mp\r\n";
    t += L"csoport        db  nyers MB  másik MB  C++ MB  más SSIM C++ SSIM  más p1  C++ p1  megtakarítás másik / C++\r\n";
    std::map<std::wstring, std::vector<const Row*>> groups;
    for (auto& r : rows) if (r.valid) { groups[r.grp].push_back(&r); groups[L"~ÖSSZES"].push_back(&r); }
    for (auto& g : groups) {
        double R = 0, O = 0, U = 0, os = 0, s = 0, op = 0, p = 0;
        for (auto* r : g.second) { R += r->raw; O += r->oth; U += r->ours; os += r->os; s += r->s; op += r->op1; p += r->p1; }
        double n = (double)g.second.size();
        std::wstring name = g.first == L"~ÖSSZES" ? L"ÖSSZES" : g.first;
        t += Pad(name, 12) + Pad(std::to_wstring(g.second.size()), 5, true) + Pad(FmtDec(R / 1e6, 1), 10, true) +
             Pad(FmtDec(O / 1e6, 1), 10, true) + Pad(FmtDec(U / 1e6, 1), 8, true) + Pad(FmtDec(os / n, 4), 10, true) +
             Pad(FmtDec(s / n, 4), 9, true) + Pad(FmtDec(op / n, 3), 8, true) + Pad(FmtDec(p / n, 3), 8, true) + L"  " +
             Pad(FmtPct(1 - O / R), 6, true) + L" / " + Pad(FmtPct(1 - U / R), 6, true) + L"\r\n";
    }
    WriteLog(a.Opt(L"--log"), t);
    Print(t);
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    Args a;
    for (int i = 0; i < argc; i++) a.a.push_back(argv[i]);
    LocalFree(argv);

    if (a.Has(L"--batch") || a.Has(L"--bench") || (a.a.size() == 4 && a.a[1] == L"--ssim")) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        // A fő szál tartja életben a COM-ot: e nélkül a munkaszálak ki-be töltögetnék a WIC-et (~50% lassulás).
        // EN: The main thread keeps COM alive: without it the worker threads would keep loading/unloading WIC (~50% slower).
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Print(L"");
        if (a.Has(L"--bench")) return Bench(a);
        if (a.Has(L"--batch")) return Batch(a);
        Raster ia, ib;
        if (!LoadImageFile(a.a[2], ia) || !LoadImageFile(a.a[3], ib)) { Print(L"a kép nem olvasható"); return 1; }
        double s, p1;
        SsimRef(Luma(ia), ia.w, ia.h).Compare(Luma(ib), s, p1);
        wchar_t b[96];
        swprintf(b, 96, L"ssim=%.6f p1=%.6f", s, p1);
        Print(b);
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui::InitCommon(inst);
#ifdef PSC_UISHOT
    if (a.a.size() >= 4 && a.a[1] == L"--prof") {
        // fejlesztői időmérés: --prof kép.jpg napló.txt
        // EN: developer timing: --prof image.jpg log.txt
        Bytes d;
        ReadFileBytes(a.a[2], d);
        LARGE_INTEGER f, t0, t1;
        QueryPerformanceFrequency(&f);
        std::wstring log;
        auto tick = [&](const wchar_t* name) {
            QueryPerformanceCounter(&t1);
            log += std::wstring(name) + L": " + FmtDec((t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart, 1) + L" ms\r\n";
            QueryPerformanceCounter(&t0);
        };
        QueryPerformanceCounter(&t0);
        { Settings st0; Outcome o0 = CompressBytes(d, st0, nullptr); tick(L"CompressBytes cold"); log += L"  size=" + std::to_wstring(o0.data.size()) + L" k=" + FmtDec(o0.k, 4) + L" msg=" + o0.msg + L"\r\n"; }
        { Settings st0 = FromPreset(L"Normál"); Result r0 = CompressFile(a.a[2], a.a[3] + L".jpg", st0, nullptr); tick(L"CompressFile"); log += L"  size=" + std::to_wstring(r0.neu) + L"\r\n"; }
        { Settings st0; Outcome o0 = CompressBytes(d, st0, nullptr); tick(L"CompressBytes warm"); }
        std::thread([&] { Settings st0; Outcome o0 = CompressBytes(d, st0, nullptr); }).join(); tick(L"CompressBytes new thread");
        Raster img;
        DecodeImage(d.data(), d.size(), false, img); tick(L"decode");
        auto y = Luma(img); tick(L"luma");
        SsimRef ref(y, img.w, img.h); tick(L"ssim ref");
        JpegInfo info; std::wstring err; ParseJpeg(d, info, err);
        Bytes e = EncodeJpeg(img, info.q0, info.q1, info.subsampling, true); tick(L"encode");
        Raster dec; DecodeImage(e.data(), e.size(), true, dec); tick(L"decode2");
        auto y2 = Luma(dec); tick(L"luma2");
        double s, p1; ref.Compare(y2, s, p1); tick(L"compare");
        Settings st; Outcome o = CompressBytes(d, st, nullptr); tick(L"CompressBytes total");
        WriteFileBytes(a.a[3], Bytes((uint8_t*)log.data(), (uint8_t*)(log.data() + log.size())));
        return 0;
    }
    if (a.a.size() >= 3 && a.a[1] == L"--uishot") {
        return UiShot(a.a);
    }
#endif
    return ui::RunGui();
}
