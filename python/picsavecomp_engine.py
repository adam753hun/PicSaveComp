"""PicSaveComp – JPEGmini-szerű, észlelés-alapú JPEG újratömörítő motor.

Működés röviden
---------------
A JPEGmini-vel tömörített képpárokból kiderült, hogy az új kvantálási táblák
jó közelítéssel így állnak elő (együtthatónként, természetes 8x8 sorrendben):

    uj = max( kerek(eredeti * A),  kerek(SZABVANYOS * k) )

ahol SZABVANYOS a JPEG szabvány (Annex K) fényerő/szín táblája, A ~ 1.05 és
`k` képenként változik. Minél nagyobb `k`, annál durvábbak a magas
frekvenciák, annál kisebb a fájl. A motor bináris kereséssel megkeresi a
legnagyobb `k`-t, amelynél a kép még megfelel a minőségi küszöbnek
(globális SSIM + a legrosszabb csempék SSIM-je a fényerő csatornán).

EN: PicSaveComp – JPEGmini-like, perception-based JPEG recompression engine.
How it works, in short: the new quantization tables are built per coefficient
(natural 8x8 order) as

    new = max( round(original * A),  round(STANDARD * k) )

where STANDARD is the JPEG standard (Annex K) luma/chroma table, A ~ 1.05 and
`k` varies per image. The larger `k`, the coarser the high frequencies and the
smaller the file. The engine binary-searches for the largest `k` at which the
image still meets the quality thresholds (global SSIM + SSIM of the worst tiles
on the luma channel).
"""
from __future__ import annotations

import io
import os
import shutil
import struct
from dataclasses import dataclass, field

import numpy as np
from PIL import Image, JpegImagePlugin
from scipy.ndimage import gaussian_filter

APP_NAME = "PicSaveComp"
VERSION = "1.2"
BUILD_DATE = "2026-12-18"
AUTHOR = "Sarkament Ádám"
COMPANY = "Dreament"
COUNTRY = "Hungary"

# JPEG szabvány (ITU T.81 Annex K) táblák, természetes (soronkénti) sorrendben –
# a Pillow is ebben a sorrendben adja/várja a táblákat.
# EN: JPEG standard (ITU T.81 Annex K) tables in natural (row-major) order –
#     Pillow also returns/expects tables in this order.
STD_LUMA = np.array([
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77,
    24, 35, 55, 64, 81, 104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101,
    72, 92, 95, 98, 112, 100, 103, 99], dtype=np.float64)
STD_CHROMA = np.array([
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99] + [99] * 32, dtype=np.float64)

LUMA_FLOOR_MUL = 1.05     # az eredeti tábla enyhe emelése (JPEGmini-ből illesztve)  EN: slight raise of the original table
CHROMA_K_RATIO = 0.92     # szín k = fényerő k * ez (JPEGmini-ből illesztve)  EN: chroma k = luma k * this
K_MAX = 2.0               # a keresés felső határa  EN: upper bound of the search
SEARCH_STEPS = 8          # bináris keresés lépései  EN: binary search steps
TILE = 32                 # csempeméret a helyi minőségvizsgálathoz  EN: tile size for the local quality check

# Előbeállítások: (globális SSIM minimum, legrosszabb 1% csempe SSIM minimum)
# EN: Presets: (global SSIM minimum, worst 1% tile SSIM minimum)
PRESETS = {
    "Óvatos": (0.990, 0.965),
    "Normál": (0.985, 0.950),
    "Erős": (0.978, 0.930),
}
DEFAULT_PRESET = "Normál"


ENCODER_BUILTIN = "Q-Tune (saját)"
ENCODER_JPEGLI = "jpegli (cjpegli.exe)"
ENCODER_AUTO = "Automatikus (Q-Tune + jpegli, a kisebb)"


def find_cjpegli() -> str | None:
    """cjpegli.exe keresése: a program melletti bin/ vagy jxl/ mappa, majd PATH."""
    # EN: Finds cjpegli.exe: bin/ or jxl/ next to the program, then PATH.
    import sys
    base = os.path.dirname(os.path.abspath(sys.executable if getattr(sys, "frozen", False) else __file__))
    for sub in ("bin", "jxl", ""):
        p = os.path.join(base, sub, "cjpegli.exe")
        if os.path.isfile(p):
            return p
    return shutil.which("cjpegli")


@dataclass
class Settings:
    ssim_min: float = PRESETS[DEFAULT_PRESET][0]
    ssim_p1_min: float = PRESETS[DEFAULT_PRESET][1]
    encoder: str = ENCODER_BUILTIN
    progressive: bool = True
    keep_metadata: bool = True
    keep_timestamp: bool = True
    min_saving: float = 0.01      # ennél kisebb nyereségnél az eredetit tartjuk meg  EN: below this gain the original is kept
    add_comment: bool = True


@dataclass
class Result:
    src: str
    dst: str
    orig_size: int = 0
    new_size: int = 0
    k: float = 0.0
    ssim: float = 1.0
    ssim_p1: float = 1.0
    status: str = ""             # "ok", "kept", "skipped", "error"  EN: "ok", "kept", "skipped", "error"
    encoder: str = ""
    message: str = ""

    @property
    def saving(self) -> float:
        return 0.0 if not self.orig_size else 1.0 - self.new_size / self.orig_size


# --------------------------------------------------------------------------- #
# Minőségmérés
# EN: Quality measurement
# --------------------------------------------------------------------------- #
def luma(im: Image.Image) -> np.ndarray:
    if im.mode == "L":
        return np.asarray(im, dtype=np.float32)
    return np.asarray(im.convert("YCbCr"), dtype=np.float32)[..., 0].copy()


class SSIMRef:
    """Előre kiszámolja a referencia kép statisztikáit, hogy a keresés gyorsabb legyen."""
    # EN: Precomputes the reference image statistics so the search runs faster.

    C1 = (0.01 * 255) ** 2
    C2 = (0.03 * 255) ** 2

    def __init__(self, ref: np.ndarray):
        self.a = ref
        self.ma = gaussian_filter(ref, 1.5)
        self.va = gaussian_filter(ref * ref, 1.5) - self.ma * self.ma

    def compare(self, b: np.ndarray) -> tuple[float, float]:
        g = lambda x: gaussian_filter(x, 1.5)
        mb = g(b)
        vb = g(b * b) - mb * mb
        cov = g(self.a * b) - self.ma * mb
        ma = self.ma
        s = ((2 * ma * mb + self.C1) * (2 * cov + self.C2)) / \
            ((ma * ma + mb * mb + self.C1) * (self.va + vb + self.C2))
        h, w = (s.shape[0] // TILE) * TILE, (s.shape[1] // TILE) * TILE
        if h == 0 or w == 0:
            return float(s.mean()), float(s.mean())
        tiles = s[:h, :w].reshape(h // TILE, TILE, w // TILE, TILE).mean((1, 3)).ravel()
        return float(s.mean()), float(np.percentile(tiles, 1))


# --------------------------------------------------------------------------- #
# JPEG szegmens-kezelés (metaadat megőrzés)
# EN: JPEG segment handling (metadata preservation)
# --------------------------------------------------------------------------- #
def _iter_segments(data: bytes):
    """(marker, teljes_szegmens_bájtok) párokat ad az SOS-ig."""
    # EN: Yields (marker, full_segment_bytes) pairs up to SOS.
    i = 2
    while i + 4 <= len(data) and data[i] == 0xFF:
        m = data[i + 1]
        if m == 0xFF:
            i += 1
            continue
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        L = struct.unpack(">H", data[i + 2:i + 4])[0]
        yield m, i, i + 2 + L
        if m == 0xDA:
            return
        i += 2 + L


def _metadata_segments(data: bytes) -> list[bytes]:
    """APP1..APP13, APP15 (EXIF, XMP, ICC, Photoshop…) és COM szegmensek.
    APP0 (JFIF) és APP14 (Adobe színtér-jelző) kimarad, azokat az új kódoló adja."""
    # EN: APP1..APP13, APP15 (EXIF, XMP, ICC, Photoshop…) and COM segments.
    #     APP0 (JFIF) and APP14 (Adobe colour transform) are skipped – the new encoder writes those.
    out = []
    for m, a, b in _iter_segments(data):
        if (0xE1 <= m <= 0xEF and m != 0xEE) or m == 0xFE:
            seg = data[a:b]
            if m == 0xFE and b"PicSaveComp" in seg:
                continue
            out.append(seg)
    return out


def _inject_segments(data: bytes, segs: list[bytes]) -> bytes:
    """Az új fájl saját APPn/COM szegmenseit lecseréli a megadottakra (APP0 marad)."""
    # EN: Replaces the new file's own APPn/COM segments with the given ones (APP0 stays).
    keep_head = bytearray(b"\xFF\xD8")
    rest_start = None
    app0 = b""
    for m, a, b in _iter_segments(data):
        if m == 0xE0 and not app0:
            app0 = data[a:b]
        elif 0xE1 <= m <= 0xEF or m == 0xFE:
            continue
        else:
            rest_start = a
            break
    if rest_start is None:
        return data
    # minden nem-APP szegmenst (DQT, SOF, DHT, SOS, …) változatlanul megtartunk
    # EN: every non-APP segment (DQT, SOF, DHT, SOS, …) is kept unchanged
    body = bytearray()
    for m, a, b in _iter_segments(data):
        if a < rest_start:
            continue
        if 0xE0 <= m <= 0xEF or m == 0xFE:
            continue
        if m == 0xDA:
            body += data[a:]
            break
        body += data[a:b]
    return bytes(keep_head + app0 + b"".join(segs) + body)


def _comment(text: str) -> bytes:
    p = text.encode("ascii", "ignore") + b"\x00"
    return b"\xFF\xFE" + struct.pack(">H", len(p) + 2) + p


# --------------------------------------------------------------------------- #
# Táblák és kódolás
# EN: Tables and encoding
# --------------------------------------------------------------------------- #
def make_tables(orig: dict, k: float) -> dict:
    """Új kvantálási táblák a `k` erősséghez (orig: Pillow quantization dict)."""
    # EN: New quantization tables for strength `k` (orig: Pillow quantization dict).
    out = {}
    for t, q in orig.items():
        q = np.asarray(q, dtype=np.float64)
        if t == 0:
            new = np.maximum(np.round(q * (LUMA_FLOOR_MUL if k > 0 else 1.0)), np.round(STD_LUMA * k))
        else:
            new = np.maximum(q, np.round(STD_CHROMA * k * CHROMA_K_RATIO))
        out[t] = [int(v) for v in np.clip(new, 1, 255)]
    return out


def _encode(im: Image.Image, tables: dict, subsampling, progressive: bool) -> bytes:
    buf = io.BytesIO()
    qt = [tables[t] for t in sorted(tables)]
    kw = dict(qtables=qt, optimize=True, progressive=progressive)
    if subsampling is not None and subsampling >= 0 and im.mode != "L":
        kw["subsampling"] = subsampling
    im.save(buf, "JPEG", **kw)
    return buf.getvalue()


# --------------------------------------------------------------------------- #
# Fő függvény
# EN: Main function
# --------------------------------------------------------------------------- #
def compress_bytes(data: bytes, settings: Settings, cancel=None):
    """Visszaad: (új_bájtok vagy None, k, ssim, ssim_p1, üzenet)."""
    # EN: Returns: (new_bytes or None, k, ssim, ssim_p1, message).
    if settings.encoder == ENCODER_AUTO:
        from dataclasses import replace
        encs = [ENCODER_BUILTIN] + ([ENCODER_JPEGLI] if find_cjpegli() else [])
        best = None
        for enc in encs:
            r = compress_bytes(data, replace(settings, encoder=enc), cancel)
            if r[4] == "megszakítva":
                return r
            if r[0] is not None and (best is None or best[0] is None or len(r[0]) < len(best[0])):
                best = r
            elif best is None:
                best = r
        return best
    im = Image.open(io.BytesIO(data))
    if im.format != "JPEG":
        return None, 0, 1, 1, "nem JPEG", ""
    if im.mode not in ("RGB", "L"):
        return None, 0, 1, 1, f"nem támogatott színmód: {im.mode}", ""
    q = getattr(im, "quantization", None)
    if not q:
        return None, 0, 1, 1, "nincs kvantálási tábla", ""
    q = {t: list(v) for t, v in q.items()}
    if im.mode == "RGB" and len(q) < 2:
        q[1] = q[0]
    try:
        sub = JpegImagePlugin.get_sampling(im)
    except Exception:
        sub = -1
    if sub not in (0, 1, 2):
        sub = 2
    im.load()
    ref = SSIMRef(luma(im))
    tmpdir = None

    if settings.encoder == ENCODER_JPEGLI:
        exe = find_cjpegli()
        if not exe:
            return None, 0, 1, 1, "cjpegli.exe nem található (tedd a bin/ mappába)", ""
        import subprocess
        import tempfile
        tmpdir = tempfile.mkdtemp(prefix="pscomp_")
        src_tmp = os.path.join(tmpdir, "in.jpg")
        out_tmp = os.path.join(tmpdir, "out.jpg")
        with open(src_tmp, "wb") as f:
            f.write(data)
        cs = {0: "444", 1: "422", 2: "420"}.get(sub, "420") if im.mode == "RGB" else None

        def encode_x(d):
            cmd = [exe, src_tmp, out_tmp, f"--distance={d:.3f}", "--progressive_level=2"]
            if cs:
                cmd.append(f"--chroma_subsampling={cs}")
            subprocess.run(cmd, check=True, capture_output=True,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            with open(out_tmp, "rb") as f:
                return f.read()
        lo, hi, first = 0.3, 4.0, None
    else:
        def encode_x(k):
            return _encode(im, make_tables(q, k), sub, settings.progressive)
        # k=0: ugyanazok a táblák, csak újrakódolás (optimalizált Huffman / progresszív)
        # EN: k=0: same tables, re-encode only (optimized Huffman / progressive)
        lo, hi, first = 0.0, K_MAX, 0.0

    def trial(x):
        enc = encode_x(x)
        s, p1 = ref.compare(luma(Image.open(io.BytesIO(enc))))
        return enc, s, p1

    def ok(s, p1):
        return s >= settings.ssim_min and p1 >= settings.ssim_p1_min

    try:
        return _search(data, settings, cancel, trial, ok, lo, hi, first)
    finally:
        if tmpdir:
            shutil.rmtree(tmpdir, ignore_errors=True)


def _search(data, settings, cancel, trial, ok, lo, hi, first):
    best = None
    s = p1 = 1.0
    if first is not None:
        enc, s, p1 = trial(first)
        if ok(s, p1):
            best = (enc, first, s, p1)
    else:
        enc, s, p1 = trial(lo)
        if not ok(s, p1):
            return None, 0, s, p1, "a minőségi küszöb a legjobb minőségen sem tartható", ""
        best = (enc, lo, s, p1)
    for _ in range(SEARCH_STEPS):
        if cancel is not None and cancel():
            return None, 0, 1, 1, "megszakítva", ""
        mid = (lo + hi) / 2
        enc, s, p1 = trial(mid)
        if ok(s, p1):
            lo = mid
            if best is None or len(enc) < len(best[0]):
                best = (enc, mid, s, p1)
        else:
            hi = mid
    if best is None:
        return None, 0, s, p1, "a minőségi küszöb újrakódolással sem tartható", ""
    enc, k, s, p1 = best
    segs = _metadata_segments(data) if settings.keep_metadata else []
    if settings.add_comment:
        tag = "jpegli d" if settings.encoder == ENCODER_JPEGLI else "Q-Tune k"
        segs.append(_comment(f"Optimized by {APP_NAME} {VERSION} {tag}={k:.3f}"))
    enc = _inject_segments(enc, segs)
    return enc, k, s, p1, "", settings.encoder


def compress_file(src: str, dst: str, settings: Settings, cancel=None) -> Result:
    r = Result(src=src, dst=dst)
    try:
        data = open(src, "rb").read()
        r.orig_size = len(data)
        enc, k, s, p1, msg, used = compress_bytes(data, settings, cancel)
        r.k, r.ssim, r.ssim_p1, r.encoder = k, s, p1, used
        os.makedirs(os.path.dirname(os.path.abspath(dst)) or ".", exist_ok=True)
        if msg == "megszakítva":
            r.status, r.message = "skipped", msg
            return r
        if enc is None or len(enc) > len(data) * (1 - settings.min_saving):
            r.status = "kept"
            r.message = msg or "nincs érdemi nyereség – eredeti megtartva"
            if os.path.abspath(src) != os.path.abspath(dst):
                shutil.copy2(src, dst)
            r.new_size = r.orig_size
            return r
        tmp = dst + ".pscomp.tmp"
        with open(tmp, "wb") as f:
            f.write(enc)
        if settings.keep_timestamp:
            st = os.stat(src)
            os.utime(tmp, (st.st_atime, st.st_mtime))
        os.replace(tmp, dst)
        r.new_size = len(enc)
        r.status = "ok"
    except Exception as e:  # noqa: BLE001
        r.status = "error"
        r.message = f"{type(e).__name__}: {e}"
    return r


def find_jpegs(paths, recursive=True):
    """(forrás_fájl, gyökérhez_viszonyított_útvonal) párok."""
    # EN: (source_file, path_relative_to_root) pairs.
    exts = (".jpg", ".jpeg", ".jpe", ".jfif")
    for p in paths:
        if os.path.isfile(p):
            if p.lower().endswith(exts):
                yield p, os.path.basename(p)
        elif os.path.isdir(p):
            base = os.path.basename(os.path.normpath(p))
            if recursive:
                for d, _, files in os.walk(p):
                    for f in sorted(files):
                        if f.lower().endswith(exts):
                            full = os.path.join(d, f)
                            yield full, os.path.join(base, os.path.relpath(full, p))
            else:
                for f in sorted(os.listdir(p)):
                    full = os.path.join(p, f)
                    if os.path.isfile(full) and f.lower().endswith(exts):
                        yield full, os.path.join(base, f)


def _worker(args):
    src, dst, settings = args
    return compress_file(src, dst, settings)
