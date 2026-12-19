"""PicSaveComp – Összehasonlító ablak.

Két kép (eredeti és feldolgozott) megtekintése szinkronban: a nagyítás és a
mozgatás mindkét panelen egyszerre történik. Nézetek:
  * Egymás mellett
  * Osztott (csúszkával húzható választóvonal)
  * Különbség (felerősített eltérés-térkép, hol nyúlt hozzá a tömörítés)

Önállóan is indítható:  python compare_window.py [eredeti.jpg feldolgozott.jpg]

EN: Compare window. Shows two images (original and processed) in sync: zoom and
pan happen on both panels at once. Views: side by side, split (draggable divider),
difference (amplified error map: where compression changed the image).
Can also be started on its own:  python compare_window.py [original.jpg processed.jpg]
"""
from __future__ import annotations

import os
import sys
import threading
import tkinter as tk
from tkinter import filedialog, ttk

from PIL import Image, ImageChops, ImageTk

ZOOM_STEPS = [0.05, 0.0625, 0.083, 0.1, 0.125, 0.167, 0.25, 0.333, 0.5, 0.667, 0.75, 1.0,
              1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0]
MODES = ("Egymás mellett", "Osztott", "Különbség")
BG = "#1e1e1e"
ACCENT_GOOD = "#1b8a3a"
ACCENT_BAD = "#b00020"


def human(n: int) -> str:
    if n >= 1024 * 1024:
        return f"{n / 1024 / 1024:.2f} MB"
    return f"{n / 1024:.1f} KB"


class CompareWindow(tk.Toplevel):
    def __init__(self, master, a: str | None = None, b: str | None = None, info: dict | None = None):
        super().__init__(master)
        self.title("Összehasonlítás")
        self.geometry("1280x800")
        self.minsize(760, 480)
        self.configure(bg=BG)
        self.info = info or {}
        self.ia = self.ib = self.idiff = None
        self.pa = self.pb = None
        self.zoom = 1.0
        self.fit_mode = True
        self.cx = self.cy = 0.0
        self.split = 0.5
        self.mode = tk.StringVar(value=MODES[0])
        self._pending = False
        self._drag = None
        self._photos = []
        self._build()
        if a and b:
            self.load(a, b)
        self.bind("<Key>", self._key)
        self.focus_set()

    # ------------------------------------------------------------------ UI
    def _build(self):
        # felső infósáv
        # EN: top info bar
        top = tk.Frame(self, bg="#2b2b2b")
        top.pack(fill="x")
        self.card_a = self._card(top, "EREDETI", "#3a7bd5")
        self.card_a.pack(side="left", fill="x", expand=True, padx=(8, 4), pady=6)
        self.card_s = tk.Frame(top, bg="#2b2b2b")
        self.card_s.pack(side="left", padx=10)
        self.save_big = tk.Label(self.card_s, text="–", font=("Segoe UI", 20, "bold"), fg="white", bg="#2b2b2b")
        self.save_big.pack()
        self.save_small = tk.Label(self.card_s, text="megtakarítás", font=("Segoe UI", 9), fg="#bbbbbb", bg="#2b2b2b")
        self.save_small.pack()
        self.card_b = self._card(top, "FELDOLGOZOTT", "#e0a030")
        self.card_b.pack(side="left", fill="x", expand=True, padx=(4, 8), pady=6)

        # eszköztár
        # EN: toolbar
        bar = ttk.Frame(self)
        bar.pack(fill="x", padx=6, pady=4)
        ttk.Button(bar, text="Eredeti…", command=lambda: self.pick(0)).pack(side="left")
        ttk.Button(bar, text="Feldolgozott…", command=lambda: self.pick(1)).pack(side="left", padx=(4, 12))
        ttk.Label(bar, text="Nézet:").pack(side="left")
        for m in MODES:
            ttk.Radiobutton(bar, text=m, value=m, variable=self.mode, command=self._mode_changed).pack(side="left", padx=3)
        ttk.Separator(bar, orient="vertical").pack(side="left", fill="y", padx=10)
        ttk.Button(bar, text="Illesztés", command=self.fit, width=9).pack(side="left")
        ttk.Button(bar, text="1:1", command=lambda: self.set_zoom(1.0), width=5).pack(side="left", padx=2)
        ttk.Button(bar, text="2×", command=lambda: self.set_zoom(2.0), width=4).pack(side="left", padx=2)
        ttk.Button(bar, text="4×", command=lambda: self.set_zoom(4.0), width=4).pack(side="left", padx=2)
        ttk.Button(bar, text="−", command=lambda: self.step_zoom(-1), width=3).pack(side="left", padx=(8, 2))
        ttk.Button(bar, text="+", command=lambda: self.step_zoom(1), width=3).pack(side="left", padx=2)
        self.zoom_lbl = ttk.Label(bar, text="100%", width=7, anchor="center")
        self.zoom_lbl.pack(side="left", padx=4)

        # képterület
        # EN: image area
        self.body = tk.Frame(self, bg=BG)
        self.body.pack(fill="both", expand=True)
        self.cv_a = tk.Canvas(self.body, bg=BG, highlightthickness=0, cursor="fleur")
        self.cv_b = tk.Canvas(self.body, bg=BG, highlightthickness=0, cursor="fleur")
        for cv in (self.cv_a, self.cv_b):
            cv.bind("<ButtonPress-1>", self._press)
            cv.bind("<B1-Motion>", self._move)
            cv.bind("<ButtonRelease-1>", lambda e: setattr(self, "_drag", None))
            cv.bind("<MouseWheel>", self._wheel)
            cv.bind("<Motion>", self._hover)
            cv.bind("<Double-Button-1>", lambda e: self.fit() if not self.fit_mode else self.set_zoom(1.0, e))
            cv.bind("<Configure>", lambda e: self._refit_or_redraw())
        self._layout()

        self.status = tk.StringVar(value="Görgő: nagyítás  •  Húzás: mozgatás  •  Dupla katt.: illesztés/1:1  •  "
                                         "Billentyűk: F illesztés, 1 = 100%, +/− nagyítás, Szóköz: nézetváltás")
        ttk.Label(self, textvariable=self.status, anchor="w").pack(fill="x", padx=8, pady=(2, 4))

    def _card(self, parent, title, color):
        f = tk.Frame(parent, bg="#2b2b2b")
        tk.Label(f, text=title, font=("Segoe UI", 9, "bold"), fg=color, bg="#2b2b2b").pack(anchor="w")
        f.name = tk.Label(f, text="(nincs kép)", font=("Segoe UI", 10), fg="white", bg="#2b2b2b", anchor="w")
        f.name.pack(anchor="w", fill="x")
        f.meta = tk.Label(f, text="", font=("Segoe UI", 9), fg="#bbbbbb", bg="#2b2b2b", anchor="w")
        f.meta.pack(anchor="w", fill="x")
        return f

    def _layout(self):
        for w in (self.cv_a, self.cv_b):
            w.grid_forget()
        self.body.columnconfigure(0, weight=1)
        self.body.columnconfigure(1, weight=1 if self.mode.get() == MODES[0] else 0)
        self.body.rowconfigure(0, weight=1)
        if self.mode.get() == MODES[0]:
            self.cv_a.grid(row=0, column=0, sticky="nsew", padx=(0, 2))
            self.cv_b.grid(row=0, column=1, sticky="nsew", padx=(2, 0))
        else:
            self.cv_a.grid(row=0, column=0, columnspan=2, sticky="nsew")

    # ------------------------------------------------------------ betöltés  EN: loading
    def pick(self, which):
        p = filedialog.askopenfilename(parent=self, title="Kép kiválasztása",
                                       filetypes=[("Képek", "*.jpg *.jpeg *.png *.webp *.bmp *.tif *.tiff"), ("Minden", "*.*")])
        if not p:
            return
        if which == 0:
            self.pa = p
        else:
            self.pb = p
        if self.pa and self.pb:
            self.info = {}
            self.load(self.pa, self.pb)
        else:
            self._set_card(self.card_a if which == 0 else self.card_b, p, Image.open(p))

    def load(self, a, b):
        self.pa, self.pb = a, b
        self.ia = Image.open(a).convert("RGB")
        self.ib = Image.open(b).convert("RGB")
        self.idiff = None
        self.title(f"Összehasonlítás – {os.path.basename(a)}")
        self._set_card(self.card_a, a, self.ia)
        self._set_card(self.card_b, b, self.ib)
        sa, sb = os.path.getsize(a), os.path.getsize(b)
        diff = sa - sb
        pct = diff / sa if sa else 0
        self.save_big.configure(text=f"{pct:+.1%}".replace("+", "−") if diff > 0 else f"+{-pct:.1%}",
                                fg="#4cd964" if diff > 0 else "#ff6b6b")
        self.save_small.configure(text=(f"{human(diff)} megtakarítás" if diff > 0 else f"{human(-diff)} növekedés")
                                  + f"\n{human(sa)} → {human(sb)}")
        extra = []
        if self.info.get("encoder"):
            extra.append(f"kódoló: {self.info['encoder']}")
        if self.info.get("ssim") is not None:
            extra.append(f"SSIM {self.info['ssim']:.4f}")
            self._append_meta(extra)
        else:
            self._append_meta(extra)
            threading.Thread(target=self._calc_ssim, daemon=True).start()
        self.cx, self.cy = self.ia.width / 2, self.ia.height / 2
        self.fit_mode = True
        self.after(30, self.fit)

    def _append_meta(self, extra):
        base = self.card_b.meta.cget("text").split("   •   ")[0]
        self.card_b.meta.configure(text="   •   ".join([base] + extra) if extra else base)

    def _calc_ssim(self):
        try:
            import picsavecomp_engine as E
            if self.ia.size != self.ib.size:
                return
            s, p1 = E.SSIMRef(E.luma(self.ia)).compare(E.luma(self.ib))
            self.after(0, lambda: self._append_meta(
                ([f"kódoló: {self.info['encoder']}"] if self.info.get("encoder") else []) + [f"SSIM {s:.4f}"]))
        except Exception:
            pass

    def _set_card(self, card, path, im):
        card.name.configure(text=os.path.basename(path))
        card.meta.configure(text=f"{im.width}×{im.height} px   •   {human(os.path.getsize(path))}")

    # ------------------------------------------------------------ nagyítás / mozgatás  EN: zoom / pan
    def _panes(self):
        if self.mode.get() == MODES[0]:
            return [self.cv_a, self.cv_b]
        return [self.cv_a]

    def _pane_size(self):
        c = self.cv_a
        return max(c.winfo_width(), 10), max(c.winfo_height(), 10)

    def fit(self):
        if not self.ia:
            return
        w, h = self._pane_size()
        self.zoom = min(w / self.ia.width, h / self.ia.height)
        self.cx, self.cy = self.ia.width / 2, self.ia.height / 2
        self.fit_mode = True
        self.redraw()

    def _refit_or_redraw(self):
        if self.fit_mode:
            self.fit()
        else:
            self.redraw()

    def set_zoom(self, z, event=None):
        if not self.ia:
            return
        if event is not None:
            # a kurzor alatti pont maradjon a helyén
            # EN: keep the point under the cursor in place
            w, h = self._pane_size()
            ix = self.cx + (event.x - w / 2) / self.zoom
            iy = self.cy + (event.y - h / 2) / self.zoom
            self.cx = ix - (event.x - w / 2) / z
            self.cy = iy - (event.y - h / 2) / z
        self.zoom = z
        self.fit_mode = False
        self.redraw()

    def step_zoom(self, d, event=None):
        if d > 0:
            nxt = next((z for z in ZOOM_STEPS if z > self.zoom * 1.001), ZOOM_STEPS[-1])
        else:
            nxt = next((z for z in reversed(ZOOM_STEPS) if z < self.zoom / 1.001), ZOOM_STEPS[0])
        self.set_zoom(nxt, event)

    def _wheel(self, e):
        self.step_zoom(1 if e.delta > 0 else -1, e)

    def _press(self, e):
        if self.mode.get() == MODES[1] and abs(e.x - self.split * self._pane_size()[0]) < 10:
            self._drag = ("split", e.x, e.y)
        else:
            self._drag = ("pan", e.x, e.y)

    def _move(self, e):
        if not self._drag or not self.ia:
            return
        kind, x0, y0 = self._drag
        if kind == "split":
            self.split = min(max(e.x / self._pane_size()[0], 0.0), 1.0)
        else:
            self.cx -= (e.x - x0) / self.zoom
            self.cy -= (e.y - y0) / self.zoom
            self.fit_mode = False
        self._drag = (kind, e.x, e.y)
        self.redraw()

    def _hover(self, e):
        if not self.ia:
            return
        w, h = self._pane_size()
        ix = int(self.cx + (e.x - w / 2) / self.zoom)
        iy = int(self.cy + (e.y - h / 2) / self.zoom)
        if self.mode.get() == MODES[1]:
            near = abs(e.x - self.split * w) < 10
            self.cv_a.configure(cursor="sb_h_double_arrow" if near else "fleur")
        if 0 <= ix < self.ia.width and 0 <= iy < self.ia.height:
            pa = self.ia.getpixel((ix, iy))
            pb = self.ib.getpixel((min(ix, self.ib.width - 1), min(iy, self.ib.height - 1)))
            self.status.set(f"x={ix}  y={iy}   •   eredeti RGB{pa}   feldolgozott RGB{pb}   •   nagyítás {self.zoom:.0%}")

    def _key(self, e):
        k = e.keysym.lower()
        if k == "f":
            self.fit()
        elif k == "1":
            self.set_zoom(1.0)
        elif k in ("plus", "kp_add", "equal"):
            self.step_zoom(1)
        elif k in ("minus", "kp_subtract"):
            self.step_zoom(-1)
        elif k == "space":
            i = MODES.index(self.mode.get())
            self.mode.set(MODES[(i + 1) % len(MODES)])
            self._mode_changed()

    def _mode_changed(self):
        self._layout()
        self.after(20, self._refit_or_redraw)

    # ------------------------------------------------------------ rajzolás  EN: drawing
    def _diff_image(self):
        if self.idiff is None:
            b = self.ib if self.ib.size == self.ia.size else self.ib.resize(self.ia.size)
            d = ImageChops.difference(self.ia, b).convert("L")
            self.idiff = d.point(lambda v: min(255, v * 10)).convert("RGB")
        return self.idiff

    def _render(self, im, w, h):
        """A nézet (cx, cy, zoom) szerinti kivágat, w×h vászonra. Vissza: (kép, x, y)."""
        # EN: The crop for view (cx, cy, zoom) on a w×h canvas. Returns (image, x, y).
        z = self.zoom
        x0, y0 = self.cx - w / 2 / z, self.cy - h / 2 / z
        x1, y1 = self.cx + w / 2 / z, self.cy + h / 2 / z
        bx0, by0 = max(0.0, x0), max(0.0, y0)
        bx1, by1 = min(float(im.width), x1), min(float(im.height), y1)
        if bx1 <= bx0 or by1 <= by0:
            return None, 0, 0
        ow, oh = max(1, round((bx1 - bx0) * z)), max(1, round((by1 - by0) * z))
        resample = Image.NEAREST if z >= 1 else Image.BILINEAR
        out = im.resize((ow, oh), resample, box=(bx0, by0, bx1, by1), reducing_gap=None if z >= 1 else 2.0)
        return out, round((bx0 - x0) * z), round((by0 - y0) * z)

    def redraw(self):
        if not self._pending:
            self._pending = True
            self.after_idle(self._do_redraw)

    def _do_redraw(self):
        self._pending = False
        if not self.ia:
            return
        w, h = self._pane_size()
        # a középpont ne szaladjon le a képről
        # EN: don't let the centre run off the image
        hw, hh = w / 2 / self.zoom, h / 2 / self.zoom
        self.cx = min(max(self.cx, min(hw, self.ia.width / 2)), max(self.ia.width - hw, self.ia.width / 2))
        self.cy = min(max(self.cy, min(hh, self.ia.height / 2)), max(self.ia.height - hh, self.ia.height / 2))
        self.zoom_lbl.configure(text=f"{self.zoom:.0%}")
        self._photos = []
        mode = self.mode.get()
        if mode == MODES[0]:
            pairs = [(self.cv_a, self.ia, "Eredeti"), (self.cv_b, self.ib, "Feldolgozott")]
            for cv, im, label in pairs:
                cv.delete("all")
                img, x, y = self._render(im, w, h)
                if img:
                    ph = ImageTk.PhotoImage(img)
                    self._photos.append(ph)
                    cv.create_image(x, y, image=ph, anchor="nw")
                self._label(cv, 8, 8, label)
        elif mode == MODES[1]:
            cv = self.cv_a
            cv.delete("all")
            ia, x, y = self._render(self.ia, w, h)
            ib, _, _ = self._render(self.ib, w, h)
            if ia and ib:
                if ib.size != ia.size:
                    ib = ib.resize(ia.size)
                sx = int(self.split * w) - x
                comp = ib.copy()
                if sx > 0:
                    comp.paste(ia.crop((0, 0, min(sx, ia.width), ia.height)), (0, 0))
                ph = ImageTk.PhotoImage(comp)
                self._photos.append(ph)
                cv.create_image(x, y, image=ph, anchor="nw")
            lx = int(self.split * w)
            cv.create_line(lx, 0, lx, h, fill="white", width=2)
            cv.create_oval(lx - 9, h / 2 - 9, lx + 9, h / 2 + 9, fill="white", outline="#555")
            cv.create_text(lx, h / 2, text="⇔", fill="#333", font=("Segoe UI", 9, "bold"))
            self._label(cv, 8, 8, "Eredeti")
            self._label(cv, w - 8, 8, "Feldolgozott", anchor="ne")
        else:
            cv = self.cv_a
            cv.delete("all")
            img, x, y = self._render(self._diff_image(), w, h)
            if img:
                ph = ImageTk.PhotoImage(img)
                self._photos.append(ph)
                cv.create_image(x, y, image=ph, anchor="nw")
            self._label(cv, 8, 8, "Különbség ×10 (világos = ahol a tömörítés változtatott)")

    def _label(self, cv, x, y, text, anchor="nw"):
        t = cv.create_text(x + (4 if anchor == "nw" else -4), y + 3, text=text, anchor=anchor,
                           fill="white", font=("Segoe UI", 10, "bold"))
        bb = cv.bbox(t)
        r = cv.create_rectangle(bb[0] - 5, bb[1] - 3, bb[2] + 5, bb[3] + 3, fill="#000000", outline="", stipple="gray50")
        cv.tag_lower(r, t)


def main():
    root = tk.Tk()
    root.withdraw()
    a = sys.argv[1] if len(sys.argv) > 2 else None
    b = sys.argv[2] if len(sys.argv) > 2 else None
    w = CompareWindow(root, a, b)
    w.protocol("WM_DELETE_WINDOW", root.destroy)
    root.mainloop()


if __name__ == "__main__":
    main()
