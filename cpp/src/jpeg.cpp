// JPEG fejléc-elemzés, metaadat-átültetés és saját JPEG-kódoló (külső könyvtár nélkül).
// EN: JPEG header parsing, metadata transfer and own JPEG encoder (no external library).
#include "engine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace psc {

const int kZigZag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

namespace {

struct Seg { int m, a, b; };

// Szegmensek az SOS-ig (az SOS is benne van): marker, kezdő és vég offset.
// EN: Segments up to and including SOS: marker, start and end offset.
std::vector<Seg> Segments(const Bytes& d) {
    std::vector<Seg> r;
    size_t i = 2;
    while (i + 4 <= d.size() && d[i] == 0xFF) {
        int m = d[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
        int len = (d[i + 2] << 8) | d[i + 3];
        r.push_back({m, (int)i, (int)std::min(d.size(), i + 2 + len)});
        if (m == 0xDA) break;
        i += 2 + len;
    }
    return r;
}

}  // namespace

bool ParseJpeg(const Bytes& d, JpegInfo& info, std::wstring& err) {
    info = JpegInfo();
    if (d.size() < 4 || d[0] != 0xFF || d[1] != 0xD8) { err = L"nem JPEG"; return false; }
    int raw[4][64];
    bool have[4] = {};
    int compTq[4] = {}, compH[4] = {}, compV[4] = {};
    bool sof = false;
    for (const Seg& s : Segments(d)) {
        int p = s.a + 4;
        int m = s.m;
        if (m == 0xDB) {
            while (p < s.b) {
                int pq = d[p] >> 4, tq = d[p] & 15; p++;
                if (tq > 3) { err = L"hibás DQT"; return false; }
                for (int k = 0; k < 64; k++) {
                    int v;
                    if (pq == 0) v = d[p++];
                    else { v = (d[p] << 8) | d[p + 1]; p += 2; }
                    raw[tq][kZigZag[k]] = v;
                }
                have[tq] = true;
            }
        } else if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (m != 0xC0 && m != 0xC1 && m != 0xC2) { err = L"nem támogatott JPEG típus (aritmetikai/veszteségmentes)"; return false; }
            sof = true;
            info.progressive = m == 0xC2;
            info.height = (d[p + 1] << 8) | d[p + 2];
            info.width = (d[p + 3] << 8) | d[p + 4];
            info.components = d[p + 5];
            for (int c = 0; c < info.components && c < 4; c++) {
                int q = p + 6 + c * 3;
                compH[c] = d[q + 1] >> 4; compV[c] = d[q + 1] & 15;
                compTq[c] = d[q + 2] & 3;
            }
        } else if (m == 0xEE && s.b - s.a >= 16 && d[s.a + 4] == 'A' && d[s.a + 5] == 'd') {
            info.adobeTransformNone = d[s.a + 15] == 0;
        }
    }
    if (!sof) { err = L"hiányzó SOF szegmens"; return false; }
    if (info.components > 0 && have[compTq[0]]) { info.hasQ0 = true; memcpy(info.q0, raw[compTq[0]], sizeof info.q0); }
    if (info.components > 1 && have[compTq[1]]) { info.hasQ1 = true; memcpy(info.q1, raw[compTq[1]], sizeof info.q1); }
    if (info.components == 3) {
        bool chromaOne = compH[1] == 1 && compV[1] == 1 && compH[2] == 1 && compV[2] == 1;
        if (chromaOne && compH[0] == 1 && compV[0] == 1) info.subsampling = 0;
        else if (chromaOne && compH[0] == 2 && compV[0] == 1) info.subsampling = 1;
        else info.subsampling = 2;
    }
    return true;
}

std::vector<Bytes> MetadataSegments(const Bytes& d) {
    std::vector<Bytes> list;
    for (const Seg& s : Segments(d)) {
        if ((s.m >= 0xE1 && s.m <= 0xEF && s.m != 0xEE) || s.m == 0xFE) {
            Bytes seg(d.begin() + s.a, d.begin() + s.b);
            if (s.m == 0xFE) {
                std::string t(seg.begin(), seg.end());
                if (t.find("PicSaveComp") != std::string::npos) continue;
            }
            list.push_back(std::move(seg));
        }
    }
    return list;
}

Bytes InjectSegments(const Bytes& d, const std::vector<Bytes>& segs) {
    Bytes app0, body;
    bool haveApp0 = false, started = false;
    for (const Seg& s : Segments(d)) {
        if (s.m == 0xE0 && !haveApp0 && !started) {
            app0.assign(d.begin() + s.a, d.begin() + s.b);
            haveApp0 = true;
            continue;
        }
        if ((s.m >= 0xE0 && s.m <= 0xEF) || s.m == 0xFE) continue;
        started = true;
        if (s.m == 0xDA) { body.insert(body.end(), d.begin() + s.a, d.end()); break; }
        body.insert(body.end(), d.begin() + s.a, d.begin() + s.b);
    }
    if (!started) return d;
    Bytes o;
    o.reserve(d.size() + 65536);
    o.push_back(0xFF); o.push_back(0xD8);
    o.insert(o.end(), app0.begin(), app0.end());
    for (const Bytes& s : segs) o.insert(o.end(), s.begin(), s.end());
    o.insert(o.end(), body.begin(), body.end());
    return o;
}

Bytes CommentSegment(const std::string& text) {
    size_t n = text.size() + 1;
    Bytes seg(n + 4);
    seg[0] = 0xFF; seg[1] = 0xFE;
    seg[2] = (uint8_t)((n + 2) >> 8); seg[3] = (uint8_t)((n + 2) & 255);
    memcpy(seg.data() + 4, text.c_str(), n);
    return seg;
}

// ================================================================ kódoló  EN: encoder
namespace {

struct CosTable {
    float c[64];
    CosTable() {
        const double pi = 3.14159265358979323846;
        for (int u = 0; u < 8; u++)
            for (int x = 0; x < 8; x++) {
                double cu = u == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
                c[u * 8 + x] = (float)(0.5 * cu * std::cos((2 * x + 1) * u * pi / 16));
            }
    }
};
const CosTable g_cos;

struct Comp {
    int id, h, v, tq;
    int bw = 0, bh = 0;      // kitöltött (MCU-ra kerekített) blokkrács  EN: padded block grid (rounded up to whole MCUs)
    int nbw = 0, nbh = 0;    // nem-interleaved szkenben használt blokkok  EN: blocks used in a non-interleaved scan
    std::vector<int16_t> coef;  // blokkonként 64 együttható cikcakk sorrendben  EN: 64 coefficients per block, zigzag order
};

inline void Put(Bytes& o, int v) { o.push_back((uint8_t)v); }
inline void W16(Bytes& o, int v) { Put(o, v >> 8); Put(o, v & 255); }

struct Huff {
    uint8_t bits[17] = {};
    std::vector<uint8_t> vals;
    int code[256] = {};
    int size[256] = {};
};

struct Counter {
    int64_t freq[4][257] = {};
    void Sym(int slot, int sym) { freq[slot][sym]++; }
    void Bits(int, int) {}
};

struct Writer {
    Bytes& o;
    const Huff* tables[4];
    uint64_t acc = 0;
    int nbits = 0;
    Writer(Bytes& out, Huff* t) : o(out) { for (int i = 0; i < 4; i++) tables[i] = &t[i]; }
    void Sym(int slot, int sym) { Bits(tables[slot]->code[sym], tables[slot]->size[sym]); }
    void Bits(int value, int n) {
        if (n == 0) return;
        acc = (acc << n) | ((uint32_t)value & ((1u << n) - 1));
        nbits += n;
        while (nbits >= 8) {
            uint8_t b = (uint8_t)(acc >> (nbits - 8));
            o.push_back(b);
            if (b == 0xFF) o.push_back(0);
            nbits -= 8;
        }
        acc &= (1ULL << nbits) - 1;
    }
    void Flush() {
        int pad = (8 - nbits % 8) % 8;
        if (pad > 0) Bits((1 << pad) - 1, pad);
    }
};

// Optimális Huffman-tábla (IJG libjpeg jpeg_gen_optimal_table, 16 bites korláttal).
// EN: Optimal Huffman table (IJG libjpeg jpeg_gen_optimal_table, 16-bit length limit).
void BuildHuff(const int64_t* freqIn, Huff& h) {
    int64_t freq[257];
    memcpy(freq, freqIn, sizeof(int64_t) * 256);
    bool any = false;
    for (int i = 0; i < 256; i++) if (freq[i]) { any = true; break; }
    if (!any) freq[0] = 1;
    freq[256] = 1;
    int codesize[257] = {}, others[257];
    for (int i = 0; i < 257; i++) others[i] = -1;
    for (;;) {
        int c1 = -1; int64_t v = INT64_MAX;
        for (int i = 0; i <= 256; i++) if (freq[i] && freq[i] <= v) { v = freq[i]; c1 = i; }
        int c2 = -1; v = INT64_MAX;
        for (int i = 0; i <= 256; i++) if (freq[i] && freq[i] <= v && i != c1) { v = freq[i]; c2 = i; }
        if (c2 < 0) break;
        freq[c1] += freq[c2]; freq[c2] = 0;
        codesize[c1]++;
        while (others[c1] >= 0) { c1 = others[c1]; codesize[c1]++; }
        others[c1] = c2;
        codesize[c2]++;
        while (others[c2] >= 0) { c2 = others[c2]; codesize[c2]++; }
    }
    int bits[33] = {};
    for (int i = 0; i <= 256; i++) if (codesize[i] > 0) bits[std::min(codesize[i], 32)]++;
    for (int i = 32; i > 16; i--)
        while (bits[i] > 0) {
            int j = i - 2;
            while (bits[j] == 0) j--;
            bits[i] -= 2; bits[i - 1]++; bits[j + 1] += 2; bits[j]--;
        }
    int top = 16;
    while (bits[top] == 0) top--;
    bits[top]--;   // a lefoglalt kódpont eltávolítása  EN: remove the reserved code point
    for (int i = 1; i <= 16; i++) h.bits[i] = (uint8_t)bits[i];
    h.vals.clear();
    for (int len = 1; len <= 32; len++)
        for (int s = 0; s < 256; s++)
            if (codesize[s] == len) h.vals.push_back((uint8_t)s);
    int total = 0;
    for (int i = 1; i <= 16; i++) total += bits[i];
    h.vals.resize(total);
    int code = 0, k = 0;
    for (int len = 1; len <= 16; len++) {
        for (int i = 0; i < bits[len]; i++) { h.code[h.vals[k]] = code; h.size[h.vals[k]] = len; code++; k++; }
        code <<= 1;
    }
}

void WriteDht(Bytes& o, int tc, int th, const Huff& h) {
    Put(o, 0xFF); Put(o, 0xC4);
    W16(o, 2 + 1 + 16 + (int)h.vals.size());
    Put(o, (tc << 4) | th);
    for (int i = 1; i <= 16; i++) Put(o, h.bits[i]);
    o.insert(o.end(), h.vals.begin(), h.vals.end());
}

inline int NBits(int v) {
    if (v < 0) v = -v;
    int n = 0;
    while (v) { n++; v >>= 1; }
    return n;
}

template <class S>
void EmitEobrun(S& s, int slot, int eobrun) {
    int n = NBits(eobrun) - 1;
    s.Sym(slot, n << 4);
    if (n > 0) s.Bits(eobrun, n);
}

template <class S>
void EncodeBlock(S& s, const Comp& c, size_t off, int& pred, int se) {
    int dcSlot = c.tq == 0 ? 0 : 1, acSlot = c.tq == 0 ? 2 : 3;
    int dc = c.coef[off];
    int diff = dc - pred; pred = dc;
    int n = NBits(diff);
    s.Sym(dcSlot, n);
    if (n > 0) s.Bits(diff < 0 ? diff - 1 : diff, n);
    if (se == 0) return;
    int r = 0;
    const int16_t* b = &c.coef[off];
    for (int k = 1; k <= 63; k++) {
        int v = b[k];
        if (v == 0) { r++; continue; }
        while (r > 15) { s.Sym(acSlot, 0xF0); r -= 16; }
        n = NBits(v);
        s.Sym(acSlot, (r << 4) | n);
        s.Bits(v < 0 ? v - 1 : v, n);
        r = 0;
    }
    if (r > 0) s.Sym(acSlot, 0);
}

template <class S>
void RunScan(S& s, const std::vector<Comp>& comps, const std::vector<int>& idx, int ss, int se, int mcusX, int mcusY, bool progressiveAc) {
    if (progressiveAc) {
        const Comp& c = comps[idx[0]];
        int eobrun = 0;
        const int slot = 2;
        for (int by = 0; by < c.nbh; by++)
            for (int bx = 0; bx < c.nbw; bx++) {
                const int16_t* b = &c.coef[((size_t)by * c.bw + bx) * 64];
                int r = 0;
                for (int k = ss; k <= se; k++) {
                    int v = b[k];
                    if (v == 0) { r++; continue; }
                    if (eobrun > 0) { EmitEobrun(s, slot, eobrun); eobrun = 0; }
                    while (r > 15) { s.Sym(slot, 0xF0); r -= 16; }
                    int n = NBits(v);
                    s.Sym(slot, (r << 4) | n);
                    s.Bits(v < 0 ? v - 1 : v, n);
                    r = 0;
                }
                if (r > 0) {
                    eobrun++;
                    if (eobrun == 0x7FFF) { EmitEobrun(s, slot, eobrun); eobrun = 0; }
                }
            }
        if (eobrun > 0) EmitEobrun(s, slot, eobrun);
        return;
    }
    int pred[3] = {};
    if (idx.size() == 1) {
        const Comp& c = comps[idx[0]];
        for (int by = 0; by < c.nbh; by++)
            for (int bx = 0; bx < c.nbw; bx++)
                EncodeBlock(s, c, ((size_t)by * c.bw + bx) * 64, pred[idx[0]], se);
        return;
    }
    for (int my = 0; my < mcusY; my++)
        for (int mx = 0; mx < mcusX; mx++)
            for (int ci : idx) {
                const Comp& c = comps[ci];
                for (int v = 0; v < c.v; v++)
                    for (int h = 0; h < c.h; h++) {
                        int bx = mx * c.h + h, by = my * c.v + v;
                        EncodeBlock(s, c, ((size_t)by * c.bw + bx) * 64, pred[ci], se);
                    }
            }
}

// interleavedDcAc = true: MCU-sorrend (alapvonalas teljes szken vagy progresszív DC szken);
// különben egy komponens Ss..Se sávja EOB-futamokkal (progresszív AC első szken, Al = 0).
// EN: interleavedDcAc = true: MCU order (full baseline scan or progressive DC scan);
//     otherwise the Ss..Se band of one component with EOB runs (progressive first AC scan, Al = 0).
void EncodeScan(Bytes& o, const std::vector<Comp>& comps, const std::vector<int>& idx, int ss, int se, int mcusX, int mcusY, bool interleavedDcAc) {
    bool progressiveAc = !interleavedDcAc;
    bool dcOnly = interleavedDcAc && se == 0;
    Counter cnt;
    RunScan(cnt, comps, idx, ss, se, mcusX, mcusY, progressiveAc);
    Huff tables[4];
    bool used[4] = {};
    for (int s = 0; s < 4; s++) {
        for (int i = 0; i < 257; i++) if (cnt.freq[s][i]) { used[s] = true; break; }
        if (used[s]) BuildHuff(cnt.freq[s], tables[s]);
    }
    if (used[0]) WriteDht(o, 0, 0, tables[0]);
    if (used[1]) WriteDht(o, 0, 1, tables[1]);
    if (used[2]) WriteDht(o, 1, 0, tables[2]);
    if (used[3]) WriteDht(o, 1, 1, tables[3]);
    Put(o, 0xFF); Put(o, 0xDA);
    W16(o, 6 + 2 * (int)idx.size());
    Put(o, (int)idx.size());
    for (int ci : idx) {
        const Comp& c = comps[ci];
        int td = progressiveAc ? 0 : (c.tq == 0 ? 0 : 1);
        int ta = dcOnly ? 0 : (progressiveAc ? 0 : (c.tq == 0 ? 0 : 1));
        Put(o, c.id);
        Put(o, (td << 4) | ta);
    }
    Put(o, ss); Put(o, se); Put(o, 0);
    Writer w(o, tables);
    RunScan(w, comps, idx, ss, se, mcusX, mcusY, progressiveAc);
    w.Flush();
}

void FdctQuantize(const float* plane, int stride, Comp& c, const int* q) {
    const float* cs = g_cos.c;
    ParallelFor(c.bh, [&](int by) {
        float blk[64], tmp[64];
        for (int bx = 0; bx < c.bw; bx++) {
            size_t base = (size_t)by * 8 * stride + (size_t)bx * 8;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                    blk[y * 8 + x] = plane[base + (size_t)y * stride + x] - 128.0f;
            for (int y = 0; y < 8; y++)
                for (int u = 0; u < 8; u++) {
                    float s = 0;
                    for (int x = 0; x < 8; x++) s += cs[u * 8 + x] * blk[y * 8 + x];
                    tmp[y * 8 + u] = s;
                }
            int16_t* out = &c.coef[((size_t)by * c.bw + bx) * 64];
            for (int k = 0; k < 64; k++) {
                int n = kZigZag[k];
                int v = n >> 3, u = n & 7;
                float s = 0;
                for (int y = 0; y < 8; y++) s += cs[v * 8 + y] * tmp[y * 8 + u];
                float f = s / (float)q[n];
                int iq = (int)(f >= 0 ? f + 0.5f : f - 0.5f);
                int lim = k == 0 ? 2047 : 1023;   // 8 bites JPEG: DC ≤ 11 bit, AC ≤ 10 bit  EN: 8-bit JPEG: DC ≤ 11 bits, AC ≤ 10 bits
                if (iq > lim) iq = lim; else if (iq < -lim) iq = -lim;
                out[k] = (int16_t)iq;
            }
        }
    });
}

}  // namespace

Bytes EncodeJpeg(const Raster& img, const int* qLuma, const int* qChroma, int subsampling, bool progressive) {
    const int W = img.w, H = img.h;
    const bool gray = img.ch == 1;
    int hy = 1, vy = 1;
    if (!gray) { if (subsampling == 1) hy = 2; else if (subsampling == 2) { hy = 2; vy = 2; } }
    const int hmax = hy, vmax = vy;
    const int mcuW = 8 * hmax, mcuH = 8 * vmax;
    const int mcusX = (W + mcuW - 1) / mcuW, mcusY = (H + mcuH - 1) / mcuH;
    const int PW = mcusX * mcuW, PH = mcusY * mcuH;

    // színtér-konverzió (JFIF) a kitöltött síkokra, szél-ismétléssel
    // EN: colour conversion (JFIF) into the padded planes, with edge replication
    std::vector<float> Y((size_t)PW * PH), Cb, Cr;
    if (!gray) { Cb.resize(Y.size()); Cr.resize(Y.size()); }
    const uint8_t* d = img.data.data();
    ParallelFor(PH, [&](int y) {
        int sy = std::min(y, H - 1);
        size_t row = (size_t)y * PW;
        for (int x = 0; x < PW; x++) {
            int sx = std::min(x, W - 1);
            if (gray) {
                Y[row + x] = d[(size_t)sy * W + sx];
            } else {
                size_t p = ((size_t)sy * W + sx) * 3;
                float r = d[p], g = d[p + 1], b = d[p + 2];
                Y[row + x] = 0.299f * r + 0.587f * g + 0.114f * b;
                Cb[row + x] = -0.168736f * r - 0.331264f * g + 0.5f * b + 128.0f;
                Cr[row + x] = 0.5f * r - 0.418688f * g - 0.081312f * b + 128.0f;
            }
        }
    });

    std::vector<Comp> comps;
    if (gray) comps.push_back({1, 1, 1, 0});
    else { comps.push_back({1, hy, vy, 0}); comps.push_back({2, 1, 1, 1}); comps.push_back({3, 1, 1, 1}); }
    std::vector<float>* planes[3] = {&Y, &Cb, &Cr};
    const int* qt[2] = {qLuma, qChroma ? qChroma : qLuma};

    for (size_t ci = 0; ci < comps.size(); ci++) {
        Comp& c = comps[ci];
        int fx = hmax / c.h, fy = vmax / c.v;
        int cw = PW / fx, chh = PH / fy;
        const float* plane = planes[ci]->data();
        std::vector<float> ds;
        if (fx > 1 || fy > 1) {
            ds.resize((size_t)cw * chh);
            float inv = 1.0f / (fx * fy);
            const float* src = plane;
            ParallelFor(chh, [&](int y) {
                for (int x = 0; x < cw; x++) {
                    float s = 0;
                    for (int dy = 0; dy < fy; dy++)
                        for (int dx = 0; dx < fx; dx++)
                            s += src[(size_t)(y * fy + dy) * PW + x * fx + dx];
                    ds[(size_t)y * cw + x] = s * inv;
                }
            });
            plane = ds.data();
        }
        c.bw = cw / 8; c.bh = chh / 8;
        int compW = (W * c.h + hmax - 1) / hmax, compH = (H * c.v + vmax - 1) / vmax;
        c.nbw = (compW + 7) / 8; c.nbh = (compH + 7) / 8;
        c.coef.assign((size_t)c.bw * c.bh * 64, 0);
        FdctQuantize(plane, cw, c, qt[c.tq]);
    }

    Bytes o;
    o.reserve((size_t)W * H / 2 + 4096);
    Put(o, 0xFF); Put(o, 0xD8);
    static const uint8_t jfif[18] = {0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
    o.insert(o.end(), jfif, jfif + 18);
    int nt = gray ? 1 : 2;
    for (int t = 0; t < nt; t++) {
        Put(o, 0xFF); Put(o, 0xDB); W16(o, 67); Put(o, t);
        for (int k = 0; k < 64; k++) Put(o, std::max(1, std::min(255, qt[t][kZigZag[k]])));
    }
    Put(o, 0xFF); Put(o, progressive ? 0xC2 : 0xC0);
    W16(o, 8 + 3 * (int)comps.size()); Put(o, 8); W16(o, H); W16(o, W); Put(o, (int)comps.size());
    for (const Comp& c : comps) { Put(o, c.id); Put(o, (c.h << 4) | c.v); Put(o, c.tq); }

    std::vector<int> all;
    for (size_t i = 0; i < comps.size(); i++) all.push_back((int)i);
    if (!progressive) {
        EncodeScan(o, comps, all, 0, 63, mcusX, mcusY, true);
    } else {
        EncodeScan(o, comps, all, 0, 0, mcusX, mcusY, true);   // DC, minden komponens együtt  EN: DC, all components together
        if (gray) {
            EncodeScan(o, comps, {0}, 1, 5, mcusX, mcusY, false);
            EncodeScan(o, comps, {0}, 6, 63, mcusX, mcusY, false);
        } else {
            EncodeScan(o, comps, {0}, 1, 5, mcusX, mcusY, false);
            EncodeScan(o, comps, {1}, 1, 63, mcusX, mcusY, false);
            EncodeScan(o, comps, {2}, 1, 63, mcusX, mcusY, false);
            EncodeScan(o, comps, {0}, 6, 63, mcusX, mcusY, false);
        }
    }
    Put(o, 0xFF); Put(o, 0xD9);
    return o;
}

}  // namespace psc
