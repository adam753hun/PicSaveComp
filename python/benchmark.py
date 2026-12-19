"""Összemérés a JPEGmini-vel.

Használat:
    python benchmark.py <nyers_mappa> <jpegmini_mappa> [--preset Normál] [--ssim 0.985 --p1 0.95] [--out mappa]

A két mappában azonos relatív útvonalú fájlpárokat keres. Minden nyers képet
újratömörít a PicSaveComp motorral, és táblázatban összeveti a JPEGmini
eredményével (méret + SSIM a nyers képhez képest).

EN: Benchmark against JPEGmini.
Usage: python benchmark.py <raw_folder> <jpegmini_folder> [--preset Normál] [--ssim 0.985 --p1 0.95]
Looks for file pairs with the same relative path in both folders, recompresses every
raw image with the PicSaveComp engine and compares the result with JPEGmini's
(file size + SSIM against the raw image) in a table.
"""
import argparse
import io
import os
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

import picsavecomp_engine as E


def job(args):
    raw, mini, settings = args
    data = open(raw, "rb").read()
    enc, k, s, p1, msg, _ = E.compress_bytes(data, settings)
    ours = len(enc) if enc is not None and len(enc) < len(data) else len(data)
    if enc is None or len(enc) >= len(data):
        s, p1 = 1.0, 1.0
    ref = E.SSIMRef(E.luma(Image.open(io.BytesIO(data))))
    ms, mp1 = ref.compare(E.luma(Image.open(mini)))
    return dict(file=raw, raw=len(data), mini=os.path.getsize(mini), ours=ours,
                k=k, ssim=s, p1=p1, mini_ssim=ms, mini_p1=mp1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("raw")
    ap.add_argument("mini")
    ap.add_argument("--preset", default=E.DEFAULT_PRESET)
    ap.add_argument("--ssim", type=float)
    ap.add_argument("--p1", type=float)
    ap.add_argument("--workers", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--encoder", choices=("builtin", "jpegli", "auto"), default="builtin")
    a = ap.parse_args()
    st = E.Settings(*E.PRESETS[a.preset])
    st.encoder = {"builtin": E.ENCODER_BUILTIN, "jpegli": E.ENCODER_JPEGLI, "auto": E.ENCODER_AUTO}[a.encoder]
    if a.ssim:
        st.ssim_min = a.ssim
    if a.p1:
        st.ssim_p1_min = a.p1
    pairs = []
    for d, _, files in os.walk(a.raw):
        for f in files:
            if f.lower().endswith((".jpg", ".jpeg")):
                rel = os.path.relpath(os.path.join(d, f), a.raw)
                m = os.path.join(a.mini, rel)
                if os.path.exists(m):
                    pairs.append((os.path.join(d, f), m, st))
    print(f"{len(pairs)} képpár, kódoló: {st.encoder}, küszöb: SSIM>={st.ssim_min} p1>={st.ssim_p1_min}", flush=True)
    rows = []
    with ProcessPoolExecutor(a.workers) as ex:
        for i, r in enumerate(ex.map(job, pairs, chunksize=2), 1):
            rows.append(r)
            if i % 20 == 0 or i == len(pairs):
                print(f"  {i}/{len(pairs)}", flush=True)
    groups = {}
    for r in rows:
        g = os.path.relpath(r["file"], a.raw).split(os.sep)[0]
        groups.setdefault(g, []).append(r)
    groups["ÖSSZES"] = rows
    print(f"\n{'csoport':<12}{'db':>5}{'nyers MB':>10}{'JPEGmini':>10}{'PicSave':>10}"
          f"{'JM SSIM':>9}{'PS SSIM':>9}{'JM p1':>8}{'PS p1':>8}{'PS<JM db':>10}")
    for g, rs in groups.items():
        raw = sum(r["raw"] for r in rs) / 1e6
        mini = sum(r["mini"] for r in rs) / 1e6
        ours = sum(r["ours"] for r in rs) / 1e6
        print(f"{g:<12}{len(rs):>5}{raw:>10.1f}{mini:>9.1f}{'':1}{ours:>9.1f}{'':1}"
              f"{np.mean([r['mini_ssim'] for r in rs]):>9.4f}{np.mean([r['ssim'] for r in rs]):>9.4f}"
              f"{np.mean([r['mini_p1'] for r in rs]):>8.3f}{np.mean([r['p1'] for r in rs]):>8.3f}"
              f"{sum(r['ours'] < r['mini'] for r in rs):>10}")
        print(f"{'':<17}megtakarítás:  JPEGmini {1 - mini / raw:6.1%}   PicSave {1 - ours / raw:6.1%}")


if __name__ == "__main__":
    main()
