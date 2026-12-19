// PicSaveComp (C++) – motor: JPEG olvasás/írás, minőségmérés, keresés, fájlkezelés.
// EN: PicSaveComp (C++) – engine: JPEG read/write, quality metric, search, file handling.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace psc {

inline constexpr const wchar_t* kAppName = L"PicSaveComp";
inline constexpr const wchar_t* kVersion = L"1.2";
inline constexpr const char* kVersionA = "1.2";
inline constexpr const wchar_t* kBuildDate = L"2026-12-18";
inline constexpr const wchar_t* kAuthor = L"Sarkament Ádám";
inline constexpr const wchar_t* kCompany = L"Dreament";
inline constexpr const wchar_t* kCountry = L"Hungary";
inline constexpr const wchar_t* kEdition = L"C++";

using Bytes = std::vector<uint8_t>;

// ---------------------------------------------------------------- segédek  EN: helpers
extern thread_local int g_innerThreads;   // belső párhuzamosság szálanként (0 = automatikus)  EN: inner parallelism per thread (0 = automatic)
int HardwareThreads();
void ParallelFor(int n, const std::function<void(int)>& fn);

bool ReadFileBytes(const std::wstring& path, Bytes& out);
bool WriteFileBytes(const std::wstring& path, const Bytes& data);
int64_t FileSize(const std::wstring& path);
bool FileExists(const std::wstring& path);
bool DirExists(const std::wstring& path);
std::wstring DirName(const std::wstring& path);
std::wstring FileName(const std::wstring& path);
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring FullPath(const std::wstring& p);
bool PathsEqual(const std::wstring& a, const std::wstring& b);
std::wstring ExeDir();
std::wstring FmtSize(int64_t n);
std::wstring FmtDec(double v, int digits);   // tizedesvesszővel  EN: with decimal comma
std::wstring FmtPct(double v, int digits = 1);
double ParseDec(const std::wstring& s, double def);
std::wstring Utf8ToW(const std::string& s);
std::string WToUtf8(const std::wstring& s);

// ---------------------------------------------------------------- kép  EN: image
struct Raster {
    int w = 0, h = 0, ch = 3;          // ch: 3 = RGB, 1 = szürke  EN: 3 = RGB, 1 = grey
    std::vector<uint8_t> data;         // soronként, RGB sorrend  EN: row by row, RGB order
};

bool DecodeImage(const uint8_t* data, size_t n, bool forceRgb, Raster& out);
bool LoadImageFile(const std::wstring& path, Raster& out, bool forceRgb = true);
std::vector<float> Luma(const Raster& img);

class SsimRef {
public:
    SsimRef(std::vector<float> luma, int w, int h);
    void Compare(const std::vector<float>& b, double& ssim, double& p1) const;
    static constexpr int kTile = 32;
private:
    void Blur(const float* const* src, float* const* dst, int n) const;
    int w_, h_;
    std::vector<float> a_, ma_, va_;
};

// ---------------------------------------------------------------- JPEG
extern const int kZigZag[64];

struct JpegInfo {
    int width = 0, height = 0, components = 0;
    bool progressive = false;
    int subsampling = 2;                 // 0 = 4:4:4, 1 = 4:2:2, 2 = 4:2:0  EN: subsampling
    bool hasQ0 = false, hasQ1 = false;
    int q0[64] = {}, q1[64] = {};        // természetes (soronkénti) sorrend  EN: natural (row-major) order
    bool adobeTransformNone = false;
};

bool ParseJpeg(const Bytes& d, JpegInfo& out, std::wstring& err);
std::vector<Bytes> MetadataSegments(const Bytes& d);
Bytes InjectSegments(const Bytes& d, const std::vector<Bytes>& segs);
Bytes CommentSegment(const std::string& text);
Bytes EncodeJpeg(const Raster& img, const int* qLuma, const int* qChroma, int subsampling, bool progressive);

// ---------------------------------------------------------------- tömörítő  EN: compressor
enum Encoder { ENC_QTUNE = 0, ENC_JPEGLI = 1, ENC_AUTO = 2 };

struct Settings {
    double ssimMin = 0.985, p1Min = 0.950;
    int encoder = ENC_QTUNE;
    bool progressive = true, keepMeta = true, keepTime = true, addComment = true;
    double minSaving = 0.01;
};

struct Preset { const wchar_t* name; double ssim, p1; };
extern const Preset kPresets[3];
inline constexpr const wchar_t* kDefaultPreset = L"Normál";
Settings FromPreset(const std::wstring& name);

enum Status { ST_OK, ST_KEPT, ST_SKIPPED, ST_ERROR };

struct Result {
    std::wstring src, dst, msg;
    int64_t orig = 0, neu = 0;
    double k = 0, ssim = 1, p1 = 1;
    int status = ST_OK;
    int used = -1;
    double Saving() const { return orig ? 1.0 - (double)neu / (double)orig : 0.0; }
};

struct Outcome {
    Bytes data;
    bool ok = false, cancelled = false;
    double k = 0, ssim = 1, p1 = 1;
    std::wstring msg;
    int used = -1;
};

std::wstring FindCjpegli();
const wchar_t* EncoderName(int e);
Outcome CompressBytes(const Bytes& data, const Settings& st, const std::atomic<bool>* cancel);
Result CompressFile(const std::wstring& src, const std::wstring& dst, const Settings& st, const std::atomic<bool>* cancel);

struct Job { std::wstring src, rel; };
bool IsJpegPath(const std::wstring& p);
std::vector<Job> FindJpegs(const std::vector<std::wstring>& paths, bool recursive);

}  // namespace psc
