// Segédfüggvények, párhuzamosítás, képbeolvasás (Windows WIC), fényerő és SSIM.
// EN: Helpers, parallelism, image loading (Windows WIC), luma and SSIM.
#include "engine.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <shlwapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;

namespace psc {

thread_local int g_innerThreads = 0;

int HardwareThreads() {
    static int n = [] {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        return std::max(1, (int)si.dwNumberOfProcessors);
    }();
    return n;
}

namespace {
struct PforCtx {
    std::atomic<int> next{0};
    std::atomic<int> pending{0};
    int n = 0;
    const std::function<void(int)>* fn = nullptr;
    HANDLE done = nullptr;
    void Work() {
        int i;
        while ((i = next.fetch_add(1)) < n) (*fn)(i);
    }
};
void CALLBACK PforCallback(PTP_CALLBACK_INSTANCE, void* p) {
    auto* c = static_cast<PforCtx*>(p);
    c->Work();
    if (c->pending.fetch_sub(1) == 1) SetEvent(c->done);
}
}  // namespace

// Saját szálkészlet előre indított szálakkal (az alapértelmezett készlet lassan „melegszik be”).
// EN: Own thread pool with pre-started threads (the default pool is slow to "warm up").
static PTP_CALLBACK_ENVIRON PoolEnv() {
    static TP_CALLBACK_ENVIRON env;
    static PTP_CALLBACK_ENVIRON p = [] {
        InitializeThreadpoolEnvironment(&env);
        PTP_POOL pool = CreateThreadpool(nullptr);
        if (!pool) return (PTP_CALLBACK_ENVIRON) nullptr;
        SetThreadpoolThreadMaximum(pool, (DWORD)HardwareThreads() * 4);
        SetThreadpoolThreadMinimum(pool, (DWORD)HardwareThreads());
        SetThreadpoolCallbackPool(&env, pool);
        return &env;
    }();
    return p;
}

// A hívó szál is dolgozik, így beágyazva sem akad el.
// EN: The calling thread works too, so nested use cannot deadlock.
void ParallelFor(int n, const std::function<void(int)>& fn) {
    int t = g_innerThreads > 0 ? g_innerThreads : HardwareThreads();
    t = std::min(t, n);
    if (t <= 1) {
        for (int i = 0; i < n; i++) fn(i);
        return;
    }
    PforCtx c;
    c.n = n;
    c.fn = &fn;
    c.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    int submitted = 0;
    c.pending = t - 1;
    for (int k = 0; k < t - 1; k++) {
        if (TrySubmitThreadpoolCallback(PforCallback, &c, PoolEnv())) submitted++;
    }
    if (submitted < t - 1) {
        if (c.pending.fetch_sub(t - 1 - submitted) == t - 1 - submitted) SetEvent(c.done);
    }
    c.Work();
    WaitForSingleObject(c.done, INFINITE);
    CloseHandle(c.done);
}

// ---------------------------------------------------------------- fájlok, szövegek  EN: files, strings
bool ReadFileBytes(const std::wstring& path, Bytes& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart > 0x7FFFFFFF) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    DWORD rd = 0;
    bool ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &rd, nullptr) && rd == out.size());
    CloseHandle(h);
    return ok;
}

bool WriteFileBytes(const std::wstring& path, const Bytes& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size());
    CloseHandle(h);
    return ok;
}

int64_t FileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((int64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
}

bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring DirName(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? L"" : p.substr(0, i);
}

std::wstring FileName(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? p : p.substr(i + 1);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring FullPath(const std::wstring& p) {
    DWORD n = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
    if (!n) return p;
    std::wstring r(n, L'\0');
    n = GetFullPathNameW(p.c_str(), n, &r[0], nullptr);
    r.resize(n);
    return r;
}

bool PathsEqual(const std::wstring& a, const std::wstring& b) {
    std::wstring x = FullPath(a), y = FullPath(b);
    while (!x.empty() && x.back() == L'\\') x.pop_back();
    while (!y.empty() && y.back() == L'\\') y.pop_back();
    return CompareStringOrdinal(x.c_str(), (int)x.size(), y.c_str(), (int)y.size(), TRUE) == CSTR_EQUAL;
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return DirName(std::wstring(buf, n));
}

std::wstring FmtDec(double v, int digits) {
    wchar_t b[64];
    swprintf(b, 64, L"%.*f", digits, v);
    for (wchar_t* p = b; *p; p++) if (*p == L'.') *p = L',';
    return b;
}

std::wstring FmtPct(double v, int digits) { return FmtDec(v * 100.0, digits) + L"%"; }

std::wstring FmtSize(int64_t n) {
    if (n >= 1024 * 1024) return FmtDec(n / 1024.0 / 1024.0, 2) + L" MB";
    return FmtDec(n / 1024.0, 0) + L" KB";
}

double ParseDec(const std::wstring& s, double def) {
    std::wstring t = s;
    for (auto& c : t) if (c == L',') c = L'.';
    wchar_t* end = nullptr;
    double v = wcstod(t.c_str(), &end);
    return end == t.c_str() ? def : v;
}

std::wstring Utf8ToW(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring r(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n);
    return r;
}

std::string WToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n, nullptr, nullptr);
    return r;
}

// ---------------------------------------------------------------- képbeolvasás (WIC)  EN: image loading (WIC)
static IWICImagingFactory* Factory() {
    thread_local ComPtr<IWICImagingFactory> f;
    thread_local bool tried = false;
    if (!tried) {
        tried = true;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // ha a szál már STA, az is megfelel  EN: if the thread is already STA, that is fine too
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    }
    return f.Get();
}

bool DecodeImage(const uint8_t* data, size_t n, bool forceRgb, Raster& out) {
    IWICImagingFactory* f = Factory();
    if (!f || n == 0) return false;
    ComPtr<IWICStream> s;
    if (FAILED(f->CreateStream(&s)) || FAILED(s->InitializeFromMemory(const_cast<BYTE*>(data), (DWORD)n))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> fr;
    if (FAILED(dec->GetFrame(0, &fr))) return false;
    UINT w = 0, h = 0;
    fr->GetSize(&w, &h);
    WICPixelFormatGUID pf{};
    fr->GetPixelFormat(&pf);
    bool gray = !forceRgb && IsEqualGUID(pf, GUID_WICPixelFormat8bppGray);
    ComPtr<IWICFormatConverter> cv;
    if (FAILED(f->CreateFormatConverter(&cv))) return false;
    if (FAILED(cv->Initialize(fr.Get(), gray ? GUID_WICPixelFormat8bppGray : GUID_WICPixelFormat24bppRGB,
                              WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
    out.w = (int)w; out.h = (int)h; out.ch = gray ? 1 : 3;
    out.data.resize((size_t)w * h * out.ch);
    return SUCCEEDED(cv->CopyPixels(nullptr, w * out.ch, (UINT)out.data.size(), out.data.data()));
}

bool LoadImageFile(const std::wstring& path, Raster& out, bool forceRgb) {
    Bytes b;
    return ReadFileBytes(path, b) && DecodeImage(b.data(), b.size(), forceRgb, out);
}

// Fényerő: round(együttható × 64 × i) táblák, összeg >> 6 – bitre egyezik a kalibrációkor használt számítással.
// EN: Luma: round(coefficient × 64 × i) tables, sum >> 6 – bit-exact with the calibration reference.
namespace {
struct LumaTabs {
    int r[256], g[256], b[256];
    LumaTabs() {
        for (int i = 0; i < 256; i++) {
            r[i] = (int)std::floor(0.299 * 64 * i + 0.5);
            g[i] = (int)std::floor(0.587 * 64 * i + 0.5);
            b[i] = (int)std::floor(0.114 * 64 * i + 0.5);
        }
    }
};
const LumaTabs g_lt;
}  // namespace

std::vector<float> Luma(const Raster& img) {
    std::vector<float> y((size_t)img.w * img.h);
    const uint8_t* d = img.data.data();
    if (img.ch == 1) {
        for (size_t i = 0; i < y.size(); i++) y[i] = d[i];
        return y;
    }
    ParallelFor(img.h, [&](int r) {
        size_t o = (size_t)r * img.w;
        for (int x = 0; x < img.w; x++) {
            size_t p = (o + x) * 3;
            y[o + x] = (float)((g_lt.r[d[p]] + g_lt.g[d[p + 1]] + g_lt.b[d[p + 2]]) >> 6);
        }
    });
    return y;
}

// ---------------------------------------------------------------- SSIM
namespace {
constexpr float kC1 = (0.01f * 255) * (0.01f * 255);
constexpr float kC2 = (0.03f * 255) * (0.03f * 255);
constexpr int kR = 6;
struct Kernel {
    float k[2 * kR + 1];
    Kernel() {
        double s = 0, t[2 * kR + 1];
        for (int i = -kR; i <= kR; i++) { t[i + kR] = std::exp(-0.5 * i * i / (1.5 * 1.5)); s += t[i + kR]; }
        for (int i = 0; i < 2 * kR + 1; i++) k[i] = (float)(t[i] / s);
    }
};
const Kernel g_k;

inline int Reflect(int i, int n) {
    // scipy 'reflect': d c b a | a b c d | d c b a  EN: scipy 'reflect' boundary
    while (i < 0 || i >= n) {
        if (i < 0) i = -i - 1;
        if (i >= n) i = 2 * n - i - 1;
    }
    return i;
}
}  // namespace

SsimRef::SsimRef(std::vector<float> luma, int w, int h) : w_(w), h_(h), a_(std::move(luma)) {
    size_t n = a_.size();
    std::vector<float> aa(n), maa(n);
    for (size_t i = 0; i < n; i++) aa[i] = a_[i] * a_[i];
    ma_.resize(n);
    const float* src[2] = {a_.data(), aa.data()};
    float* dst[2] = {ma_.data(), maa.data()};
    Blur(src, dst, 2);
    va_.resize(n);
    for (size_t i = 0; i < n; i++) va_[i] = maa[i] - ma_[i] * ma_[i];
}

void SsimRef::Blur(const float* const* src, float* const* dst, int n) const {
    const int w = w_, h = h_;
    const float* k = g_k.k;
    const int K = 2 * kR + 1;
    std::vector<std::vector<float>> tmp(n, std::vector<float>((size_t)w * h));
    ParallelFor(h, [&](int y) {
        size_t o = (size_t)y * w;
        for (int c = 0; c < n; c++) {
            const float* s = src[c];
            float* t = tmp[c].data();
            for (int x = 0; x < w; x++) {
                float acc = 0;
                if (x >= kR && x < w - kR) {
                    const float* b = s + o + x - kR;
                    for (int i = 0; i < K; i++) acc += k[i] * b[i];
                } else {
                    for (int i = -kR; i <= kR; i++) acc += k[i + kR] * s[o + Reflect(x + i, w)];
                }
                t[o + x] = acc;
            }
        }
    });
    ParallelFor(h, [&](int y) {
        size_t o = (size_t)y * w;
        bool inner = y >= kR && y < h - kR;
        size_t rows[K];
        for (int i = -kR; i <= kR; i++) rows[i + kR] = (size_t)(inner ? y + i : Reflect(y + i, h)) * w;
        for (int c = 0; c < n; c++) {
            const float* t = tmp[c].data();
            float* d = dst[c];
            for (int x = 0; x < w; x++) {
                float acc = 0;
                for (int i = 0; i < K; i++) acc += k[i] * t[rows[i] + x];
                d[o + x] = acc;
            }
        }
    });
}

// Összevont számítás: a vízszintes menet menet közben képzi b², a·b értékeit, a függőleges menet
// pedig rögtön a pixelenkénti SSIM-et (nincs 5 teljes méretű köztes tömb) – bitre ugyanaz az eredmény.
// EN: Fused computation: the horizontal pass forms b² and a·b on the fly, the vertical pass
//     produces the per-pixel SSIM directly (no 5 full-size temporary arrays) – bit-identical result.
void SsimRef::Compare(const std::vector<float>& b, double& ssimOut, double& p1Out) const {
    const int w = w_, h = h_;
    const size_t n = b.size();
    const float* k = g_k.k;
    const int K = 2 * kR + 1;
    const float* A = a_.data();
    const float* B = b.data();
    std::vector<float> t0(n), t1(n), t2(n);
    ParallelFor(h, [&](int y) {
        size_t o = (size_t)y * w;
        for (int x = 0; x < w; x++) {
            float s0 = 0, s1 = 0, s2 = 0;
            if (x >= kR && x < w - kR) {
                const float* pb = B + o + x - kR;
                const float* pa = A + o + x - kR;
                for (int i = 0; i < K; i++) {
                    float bv = pb[i];
                    s0 += k[i] * bv;
                    s1 += k[i] * (bv * bv);
                    s2 += k[i] * (pa[i] * bv);
                }
            } else {
                for (int i = -kR; i <= kR; i++) {
                    size_t j = o + Reflect(x + i, w);
                    float bv = B[j];
                    s0 += k[i + kR] * bv;
                    s1 += k[i + kR] * (bv * bv);
                    s2 += k[i + kR] * (A[j] * bv);
                }
            }
            t0[o + x] = s0; t1[o + x] = s1; t2[o + x] = s2;
        }
    });
    const int tw = w / kTile, th = h / kTile;
    const int twc = std::max(1, tw);
    std::vector<double> rowSum(h), rowTiles((size_t)h * twc);
    ParallelFor(h, [&](int y) {
        size_t o = (size_t)y * w;
        bool inner = y >= kR && y < h - kR;
        size_t rows[2 * kR + 1];
        for (int i = -kR; i <= kR; i++) rows[i + kR] = (size_t)(inner ? y + i : Reflect(y + i, h)) * w;
        double rs = 0;
        double* lt = &rowTiles[(size_t)y * twc];
        for (int x = 0; x < w; x++) {
            float m2 = 0, mbb = 0, mab = 0;
            for (int i = 0; i < K; i++) {
                size_t j = rows[i] + x;
                m2 += k[i] * t0[j];
                mbb += k[i] * t1[j];
                mab += k[i] * t2[j];
            }
            size_t ii = o + x;
            float m1 = ma_[ii];
            float vb = mbb - m2 * m2;
            float cov = mab - m1 * m2;
            float s = ((2 * m1 * m2 + kC1) * (2 * cov + kC2)) / ((m1 * m1 + m2 * m2 + kC1) * (va_[ii] + vb + kC2));
            rs += s;
            int tx = x / kTile;
            if (tx < tw) lt[tx] += s;
        }
        rowSum[y] = rs;
    });
    double total = 0;
    for (int y = 0; y < h; y++) total += rowSum[y];
    double mean = total / ((double)w * h);
    ssimOut = mean;
    p1Out = mean;
    if (tw == 0 || th == 0) return;
    std::vector<double> tiles((size_t)tw * th, 0.0);
    for (int y = 0; y < th * kTile; y++) {
        const double* lt = &rowTiles[(size_t)y * tw];
        double* tr = &tiles[(size_t)(y / kTile) * tw];
        for (int tx = 0; tx < tw; tx++) tr[tx] += lt[tx];
    }
    const double inv = 1.0 / (kTile * kTile);
    for (double& t : tiles) t *= inv;
    std::sort(tiles.begin(), tiles.end());
    // numpy percentilis (lineáris interpoláció)  EN: numpy percentile (linear interpolation)
    double pos = 0.01 * (tiles.size() - 1);
    size_t lo = (size_t)std::floor(pos);
    size_t hi = std::min(lo + 1, tiles.size() - 1);
    p1Out = tiles[lo] + (tiles[hi] - tiles[lo]) * (pos - lo);
}

}  // namespace psc
