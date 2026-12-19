// Újratömörítő: képenként megkeresi a legerősebb, még elfogadható tömörítést.
// EN: Recompressor: finds, per image, the strongest still acceptable compression.
#include "engine.h"
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace psc {

const Preset kPresets[3] = {
    {L"Óvatos", 0.990, 0.965},
    {L"Normál", 0.985, 0.950},
    {L"Erős", 0.978, 0.930},
};

Settings FromPreset(const std::wstring& name) {
    const Preset* p = &kPresets[1];
    for (const Preset& x : kPresets)
        if (CompareStringOrdinal(x.name, -1, name.c_str(), -1, TRUE) == CSTR_EQUAL) p = &x;
    Settings s;
    s.ssimMin = p->ssim;
    s.p1Min = p->p1;
    return s;
}

namespace {

// ---- Q-Tune paraméterek (lásd a fejlesztői jegyzetet)
// EN: Q-Tune parameters
const int kStdLuma[64] = {
    16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
struct StdChroma {
    int t[64];
    StdChroma() {
        static const int top[16] = {17, 18, 24, 47, 18, 21, 26, 66, 24, 26, 56, 99, 47, 66, 99, 99};
        for (int i = 0; i < 64; i++) t[i] = 99;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) t[r * 8 + c] = top[r * 4 + c];
    }
};
const StdChroma g_stdChroma;
constexpr double kLumaFloorMul = 1.05;
constexpr double kChromaKRatio = 0.92;
constexpr double kKMax = 2.0;
constexpr int kSearchSteps = 8;

inline int Clamp255(double v) { return (int)std::max(1.0, std::min(255.0, v)); }

// Math.Round / numpy.round: félértéknél páros felé (az alapértelmezett lebegőpontos kerekítési mód)
// EN: Math.Round / numpy.round: ties to even (the default floating-point rounding mode)
inline double RoundEven(double v) { return std::nearbyint(v); }

void MakeTables(const int* q0, const int* q1, double k, int* l, int* c) {
    for (int i = 0; i < 64; i++)
        l[i] = Clamp255(std::max(RoundEven(q0[i] * (k > 0 ? kLumaFloorMul : 1.0)), RoundEven(kStdLuma[i] * k)));
    if (q1)
        for (int i = 0; i < 64; i++)
            c[i] = Clamp255(std::max((double)q1[i], RoundEven(g_stdChroma.t[i] * k * kChromaKRatio)));
}

std::wstring NewTempDir() {
    wchar_t tmp[MAX_PATH + 1];
    GetTempPathW(MAX_PATH + 1, tmp);
    GUID g;
    CoCreateGuid(&g);
    wchar_t name[64];
    swprintf(name, 64, L"pscomp_%08lx%04x%04x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1]);
    std::wstring d = JoinPath(tmp, name);
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

void RemoveTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring p = JoinPath(dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(p);
            else DeleteFileW(p.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

bool RunHidden(const std::wstring& exe, const std::wstring& args, DWORD& exitCode) {
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;   // nincs öröklött konzol-kimenet  EN: no inherited console output
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

std::string Fmt3(double v) {
    char b[32];
    snprintf(b, sizeof b, "%.3f", v);
    return b;
}

}  // namespace

std::wstring FindCjpegli() {
    std::wstring base = ExeDir();
    for (const wchar_t* sub : {L"bin", L"jxl", L""}) {
        std::wstring p = JoinPath(JoinPath(base, sub), L"cjpegli.exe");
        if (*sub == 0) p = JoinPath(base, L"cjpegli.exe");
        if (FileExists(p)) return p;
    }
    return L"";
}

const wchar_t* EncoderName(int e) {
    switch (e) {
        case ENC_QTUNE: return L"Q-Tune";
        case ENC_JPEGLI: return L"jpegli";
        case ENC_AUTO: return L"Automatikus";
        default: return L"";
    }
}

Outcome CompressBytes(const Bytes& data, const Settings& st, const std::atomic<bool>* cancel) {
    if (st.encoder == ENC_AUTO) {
        Outcome best;
        bool haveBest = false;
        std::vector<int> encs = {ENC_QTUNE};
        if (!FindCjpegli().empty()) encs.push_back(ENC_JPEGLI);
        for (int e : encs) {
            Settings s2 = st;
            s2.encoder = e;
            Outcome r = CompressBytes(data, s2, cancel);
            if (r.cancelled) return r;
            if (!haveBest || (r.ok && (!best.ok || r.data.size() < best.data.size()))) { best = std::move(r); haveBest = true; }
        }
        return best;
    }

    Outcome res;
    JpegInfo info;
    std::wstring err;
    if (!ParseJpeg(data, info, err)) { res.msg = err; return res; }
    if (info.components != 1 && info.components != 3) {
        res.msg = L"nem támogatott színmód (" + std::to_wstring(info.components) + L" csatorna, pl. CMYK)";
        return res;
    }
    if (info.adobeTransformNone && info.components == 3) { res.msg = L"nem támogatott színmód (RGB JPEG)"; return res; }
    if (!info.hasQ0) { res.msg = L"nincs kvantálási tábla"; return res; }

    Raster img;
    if (!DecodeImage(data.data(), data.size(), false, img)) { res.msg = L"a kép nem olvasható"; return res; }
    const bool gray = img.ch == 1;
    const int* q0 = info.q0;
    const int* q1 = gray ? nullptr : (info.hasQ1 ? info.q1 : info.q0);
    SsimRef ref(Luma(img), img.w, img.h);

    std::wstring tmpDir, inTmp, outTmp, exe, csArg;
    double lo, hi;
    bool haveFirst;
    if (st.encoder == ENC_JPEGLI) {
        exe = FindCjpegli();
        if (exe.empty()) { res.msg = L"cjpegli.exe nem található (bin mappa)"; return res; }
        tmpDir = NewTempDir();
        inTmp = JoinPath(tmpDir, L"in.jpg");
        outTmp = JoinPath(tmpDir, L"out.jpg");
        if (!WriteFileBytes(inTmp, data)) { RemoveTree(tmpDir); res.msg = L"átmeneti fájl nem írható"; return res; }
        if (!gray) csArg = info.subsampling == 0 ? L" --chroma_subsampling=444" : info.subsampling == 1 ? L" --chroma_subsampling=422" : L" --chroma_subsampling=420";
        lo = 0.3; hi = 4.0; haveFirst = false;
    } else {
        lo = 0.0; hi = kKMax; haveFirst = true;
    }

    auto encode = [&](double x, Bytes& out) -> bool {
        if (st.encoder == ENC_JPEGLI) {
            std::wstring args = L"\"" + inTmp + L"\" \"" + outTmp + L"\" --distance=" + Utf8ToW(Fmt3(x)) + L" --progressive_level=2" + csArg;
            DWORD code = 1;
            if (!RunHidden(exe, args, code) || code != 0) return false;
            return ReadFileBytes(outTmp, out);
        }
        int l[64], c[64];
        MakeTables(q0, q1, x, l, c);
        out = EncodeJpeg(img, l, q1 ? c : nullptr, info.subsampling, st.progressive);
        return true;
    };
    struct Trial { Bytes enc; double s = 0, p1 = 0; bool ok = false; };
    auto trial = [&](double x) {
        Trial t;
        if (!encode(x, t.enc)) return t;
        Raster dec;
        if (!DecodeImage(t.enc.data(), t.enc.size(), true, dec)) return t;
        ref.Compare(Luma(dec), t.s, t.p1);
        t.ok = true;
        return t;
    };
    auto pass = [&](const Trial& t) { return t.ok && t.s >= st.ssimMin && t.p1 >= st.p1Min; };

    Trial best;
    bool haveBest = false;
    double bestX = 0, ls = 1, lp = 1;
    bool failed = false;
    if (haveFirst) {
        Trial t = trial(0.0);
        if (!t.ok) failed = true;
        ls = t.s; lp = t.p1;
        if (pass(t)) { best = std::move(t); bestX = 0.0; haveBest = true; }
    } else {
        Trial t = trial(lo);
        if (!t.ok) failed = true;
        else if (!pass(t)) {
            if (!tmpDir.empty()) RemoveTree(tmpDir);
            res.ssim = t.s; res.p1 = t.p1;
            res.msg = L"a minőségi küszöb a legjobb minőségen sem tartható";
            return res;
        } else { best = std::move(t); bestX = lo; haveBest = true; }
    }
    for (int i = 0; i < kSearchSteps && !failed; i++) {
        if (cancel && cancel->load()) {
            if (!tmpDir.empty()) RemoveTree(tmpDir);
            res.cancelled = true;
            res.msg = L"megszakítva";
            return res;
        }
        double mid = (lo + hi) / 2;
        Trial t = trial(mid);
        if (!t.ok) { failed = true; break; }
        ls = t.s; lp = t.p1;
        if (pass(t)) {
            lo = mid;
            if (!haveBest || t.enc.size() < best.enc.size()) { best = std::move(t); bestX = mid; haveBest = true; }
        } else {
            hi = mid;
        }
    }
    if (!tmpDir.empty()) RemoveTree(tmpDir);
    if (failed) { res.msg = st.encoder == ENC_JPEGLI ? L"cjpegli hiba" : L"kódolási hiba"; return res; }
    if (!haveBest) {
        res.ssim = ls; res.p1 = lp;
        res.msg = L"a minőségi küszöb újrakódolással sem tartható";
        return res;
    }
    std::vector<Bytes> segs;
    if (st.keepMeta) segs = MetadataSegments(data);
    if (st.addComment) {
        std::string tag = st.encoder == ENC_JPEGLI ? "jpegli d" : "Q-Tune k";
        segs.push_back(CommentSegment("Optimized by PicSaveComp " + std::string(kVersionA) + " " + tag + "=" + Fmt3(bestX)));
    }
    res.data = InjectSegments(best.enc, segs);
    res.ok = true;
    res.k = bestX; res.ssim = best.s; res.p1 = best.p1;
    res.used = st.encoder;
    return res;
}

static bool CopyTimes(const std::wstring& from, const std::wstring& to) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &a)) return false;
    HANDLE h = CreateFileW(to.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    BOOL ok = SetFileTime(h, &a.ftCreationTime, nullptr, &a.ftLastWriteTime);
    CloseHandle(h);
    return ok != FALSE;
}

Result CompressFile(const std::wstring& src, const std::wstring& dst, const Settings& st, const std::atomic<bool>* cancel) {
    Result r;
    r.src = src;
    r.dst = dst;
    Bytes data;
    if (!ReadFileBytes(src, data)) { r.status = ST_ERROR; r.msg = L"a fájl nem olvasható"; return r; }
    r.orig = (int64_t)data.size();
    Outcome o = CompressBytes(data, st, cancel);
    r.k = o.k; r.ssim = o.ssim; r.p1 = o.p1; r.used = o.used;
    if (o.cancelled) { r.status = ST_SKIPPED; r.msg = o.msg; return r; }
    std::wstring dir = DirName(FullPath(dst));
    if (!dir.empty() && !DirExists(dir)) SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (!o.ok || (double)o.data.size() > data.size() * (1 - st.minSaving)) {
        r.status = ST_KEPT;
        r.msg = o.msg.empty() ? L"nincs érdemi nyereség – eredeti megtartva" : o.msg;
        if (!PathsEqual(src, dst) && !CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
            r.status = ST_ERROR;
            r.msg = L"a kimeneti fájl nem írható";
        }
        r.neu = r.orig;
        return r;
    }
    std::wstring tmp = dst + L".pscomp.tmp";
    if (!WriteFileBytes(tmp, o.data)) { r.status = ST_ERROR; r.msg = L"a kimeneti fájl nem írható"; return r; }
    if (st.keepTime) CopyTimes(src, tmp);
    if (!MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        r.status = ST_ERROR;
        r.msg = L"a kimeneti fájl nem cserélhető";
        return r;
    }
    r.neu = (int64_t)o.data.size();
    r.status = ST_OK;
    return r;
}

bool IsJpegPath(const std::wstring& p) {
    size_t dot = p.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring e = p.substr(dot);
    for (const wchar_t* x : {L".jpg", L".jpeg", L".jpe", L".jfif"})
        if (CompareStringOrdinal(e.c_str(), -1, x, -1, TRUE) == CSTR_EQUAL) return true;
    return false;
}

static void Collect(const std::wstring& dir, bool recursive, std::vector<std::wstring>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(JoinPath(dir, L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring p = JoinPath(dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (recursive && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) Collect(p, true, out);
        } else if (IsJpegPath(p)) {
            out.push_back(p);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

std::vector<Job> FindJpegs(const std::vector<std::wstring>& paths, bool recursive) {
    std::vector<Job> jobs;
    for (const std::wstring& p : paths) {
        if (FileExists(p)) {
            if (IsJpegPath(p)) jobs.push_back({p, FileName(p)});
        } else if (DirExists(p)) {
            std::wstring root = FullPath(p);
            while (root.size() > 3 && root.back() == L'\\') root.pop_back();
            std::wstring base = FileName(root);
            std::vector<std::wstring> files;
            Collect(root, recursive, files);
            std::sort(files.begin(), files.end(), [](const std::wstring& a, const std::wstring& b) {
                return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_LESS_THAN;
            });
            for (const std::wstring& f : files) jobs.push_back({f, JoinPath(base, f.substr(root.size() + 1))});
        }
    }
    return jobs;
}

}  // namespace psc
