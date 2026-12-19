"""PicSaveComp – grafikus felület az észlelés-alapú JPEG újratömörítőhöz."""
# EN: PicSaveComp – graphical user interface for the perception-based JPEG recompressor.
from __future__ import annotations

import multiprocessing
import os
import queue
import threading
import time
import tkinter as tk
from concurrent.futures import ProcessPoolExecutor
from tkinter import filedialog, messagebox, ttk

import platform
import sys

import numpy
import PIL
import scipy

import picsavecomp_engine as E
from compare_window import CompareWindow
from picsavecomp_help import CHANGELOG, HELP

CUSTOM = "Egyéni"
STATUS_TEXT = {"ok": "Kész", "kept": "Eredeti marad", "skipped": "Kihagyva", "error": "Hiba"}


def short_encoder(name: str) -> str:
    if name == E.ENCODER_BUILTIN:
        return "Q-Tune"
    if name == E.ENCODER_JPEGLI:
        return "jpegli"
    return name or ""


def human(n: int) -> str:
    if n >= 1024 * 1024:
        return f"{n / 1024 / 1024:.2f} MB"
    return f"{n / 1024:.0f} KB"


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title(f"{E.APP_NAME} {E.VERSION} – JPEG újratömörítő")
        self.geometry("1100x680")
        self.minsize(900, 520)
        try:
            ttk.Style().theme_use("vista")
        except tk.TclError:
            pass
        self.items: dict[str, dict] = {}       # iid -> {src, rel, result}  EN: iid -> {src, rel, result}
        self.q: queue.Queue = queue.Queue()
        self.stop_flag = threading.Event()
        self.running = False
        self._build()
        self.after(100, self._poll)

    # ------------------------------------------------------------------ UI
    def _build_menu(self):
        m = tk.Menu(self)
        f = tk.Menu(m, tearoff=0)
        f.add_command(label="Fájlok hozzáadása…", command=self.add_files, accelerator="Ctrl+O")
        f.add_command(label="Mappa hozzáadása…", command=self.add_folder)
        f.add_command(label="Lista törlése", command=self.clear)
        f.add_separator()
        f.add_command(label="Kilépés", command=self.destroy)
        m.add_cascade(label="Fájl", menu=f)
        t = tk.Menu(m, tearoff=0)
        t.add_command(label="Kijelölt kép összehasonlítása", command=self.compare_selected)
        t.add_command(label="Két tetszőleges kép összehasonlítása…", command=self.compare_any)
        m.add_cascade(label="Eszközök", menu=t)
        h = tk.Menu(m, tearoff=0)
        h.add_command(label="Segítség", command=self.help, accelerator="F1")
        h.add_separator()
        h.add_command(label="Névjegy", command=self.about)
        m.add_cascade(label="Súgó", menu=h)
        self.config(menu=m)
        self.bind("<F1>", lambda e: self.help())
        self.bind("<Control-o>", lambda e: self.add_files())

    def _build(self):
        self._build_menu()
        pad = dict(padx=6, pady=4)
        top = ttk.Frame(self)
        top.pack(fill="x", **pad)
        ttk.Button(top, text="Fájlok hozzáadása…", command=self.add_files).pack(side="left")
        ttk.Button(top, text="Mappa hozzáadása…", command=self.add_folder).pack(side="left", padx=4)
        ttk.Button(top, text="Lista törlése", command=self.clear).pack(side="left")
        self.recursive = tk.BooleanVar(value=True)
        ttk.Checkbutton(top, text="Almappákkal együtt", variable=self.recursive).pack(side="left", padx=10)
        ttk.Button(top, text="Névjegy", command=self.about).pack(side="right")
        ttk.Button(top, text="Súgó", command=self.help).pack(side="right", padx=4)
        ttk.Button(top, text="Összehasonlítás", command=self.compare_selected).pack(side="right", padx=4)

        # kimenet
        # EN: output
        out = ttk.LabelFrame(self, text="Kimenet")
        out.pack(fill="x", **pad)
        self.out_mode = tk.StringVar(value="folder")
        ttk.Radiobutton(out, text="Külön mappába:", value="folder", variable=self.out_mode,
                        command=self._sync_out).grid(row=0, column=0, sticky="w", **pad)
        self.out_dir = tk.StringVar(value="")
        self.out_entry = ttk.Entry(out, textvariable=self.out_dir)
        self.out_entry.grid(row=0, column=1, sticky="ew", **pad)
        self.out_btn = ttk.Button(out, text="Tallózás…", command=self.pick_out)
        self.out_btn.grid(row=0, column=2, **pad)
        ttk.Radiobutton(out, text="Eredeti fájlok felülírása", value="inplace", variable=self.out_mode,
                        command=self._sync_out).grid(row=1, column=0, columnspan=2, sticky="w", **pad)
        out.columnconfigure(1, weight=1)

        # beállítások
        # EN: settings
        st = ttk.LabelFrame(self, text="Beállítások")
        st.pack(fill="x", **pad)
        ttk.Label(st, text="Erősség:").grid(row=0, column=0, sticky="w", **pad)
        self.preset = tk.StringVar(value=E.DEFAULT_PRESET)
        cb = ttk.Combobox(st, textvariable=self.preset, state="readonly", width=10,
                          values=list(E.PRESETS) + [CUSTOM])
        cb.grid(row=0, column=1, sticky="w", **pad)
        cb.bind("<<ComboboxSelected>>", lambda e: self._apply_preset())
        ttk.Label(st, text="SSIM min.:").grid(row=0, column=2, sticky="e", **pad)
        self.ssim = tk.DoubleVar(value=E.PRESETS[E.DEFAULT_PRESET][0])
        self.ssim_sp = ttk.Spinbox(st, from_=0.90, to=0.999, increment=0.001, width=7,
                                   textvariable=self.ssim, format="%.3f")
        self.ssim_sp.grid(row=0, column=3, **pad)
        ttk.Label(st, text="Legrosszabb 1% csempe min.:").grid(row=0, column=4, sticky="e", **pad)
        self.p1 = tk.DoubleVar(value=E.PRESETS[E.DEFAULT_PRESET][1])
        self.p1_sp = ttk.Spinbox(st, from_=0.80, to=0.999, increment=0.005, width=7,
                                 textvariable=self.p1, format="%.3f")
        self.p1_sp.grid(row=0, column=5, **pad)

        ttk.Label(st, text="Kódoló:").grid(row=1, column=0, sticky="w", **pad)
        encs = [E.ENCODER_BUILTIN] + ([E.ENCODER_JPEGLI, E.ENCODER_AUTO] if E.find_cjpegli() else [])
        self.encoder = tk.StringVar(value=encs[-1])
        ttk.Combobox(st, textvariable=self.encoder, state="readonly", width=38, values=encs) \
            .grid(row=1, column=1, columnspan=2, sticky="w", **pad)
        if len(encs) == 1:
            ttk.Label(st, text="(jpegli-hez tedd a cjpegli.exe-t a bin\\ mappába)", foreground="gray") \
                .grid(row=1, column=3, columnspan=3, sticky="w", **pad)
        opts = ttk.Frame(st)
        opts.grid(row=2, column=0, columnspan=6, sticky="w")
        self.keep_meta = tk.BooleanVar(value=True)
        self.keep_time = tk.BooleanVar(value=True)
        self.progressive = tk.BooleanVar(value=True)
        ttk.Checkbutton(opts, text="Metaadatok megőrzése (EXIF, ICC, XMP)", variable=self.keep_meta).pack(side="left", **pad)
        ttk.Checkbutton(opts, text="Dátum megőrzése", variable=self.keep_time).pack(side="left", **pad)
        ttk.Checkbutton(opts, text="Progresszív JPEG", variable=self.progressive).pack(side="left", **pad)
        ttk.Label(opts, text="Párhuzamos szálak:").pack(side="left", padx=(16, 2))
        self.workers = tk.IntVar(value=max(1, (os.cpu_count() or 2) - 1))
        ttk.Spinbox(opts, from_=1, to=os.cpu_count() or 8, width=4, textvariable=self.workers).pack(side="left")
        self._apply_preset()

        # lista
        # EN: list
        mid = ttk.Frame(self)
        mid.pack(fill="both", expand=True, **pad)
        cols = ("orig", "new", "save", "ssim", "enc", "status")
        self.tree = ttk.Treeview(mid, columns=cols, show="tree headings", selectmode="extended")
        self.tree.heading("#0", text="Fájl")
        for c, t, w in zip(cols, ("Eredeti", "Új", "Megtakarítás", "SSIM / p1", "Kódoló", "Állapot"),
                           (85, 85, 90, 105, 80, 190)):
            self.tree.heading(c, text=t)
            self.tree.column(c, width=w, anchor="w" if c in ("status", "enc") else "e", stretch=False)
        self.tree.column("#0", width=380)
        sb = ttk.Scrollbar(mid, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=sb.set)
        self.tree.pack(side="left", fill="both", expand=True)
        sb.pack(side="right", fill="y")
        self.tree.bind("<Double-1>", self.compare_selected)
        self.tree.tag_configure("error", foreground="#b00020")
        self.tree.tag_configure("kept", foreground="#777777")

        # alsó sáv
        # EN: bottom bar
        bot = ttk.Frame(self)
        bot.pack(fill="x", **pad)
        self.progress = ttk.Progressbar(bot, mode="determinate")
        self.progress.pack(side="left", fill="x", expand=True)
        self.start_btn = ttk.Button(bot, text="Indítás", command=self.start)
        self.start_btn.pack(side="left", padx=6)
        self.stop_btn = ttk.Button(bot, text="Leállítás", command=self.stop, state="disabled")
        self.stop_btn.pack(side="left")
        self.summary = tk.StringVar(value="Adj hozzá JPEG fájlokat vagy mappát. Dupla kattintás egy sorra: összehasonlítás.")
        ttk.Label(self, textvariable=self.summary, anchor="w").pack(fill="x", padx=8, pady=(0, 6))
        self._sync_out()

    def _apply_preset(self):
        p = self.preset.get()
        custom = p == CUSTOM
        for w in (self.ssim_sp, self.p1_sp):
            w.configure(state="normal" if custom else "disabled")
        if not custom:
            self.ssim.set(E.PRESETS[p][0])
            self.p1.set(E.PRESETS[p][1])

    def _sync_out(self):
        s = "normal" if self.out_mode.get() == "folder" else "disabled"
        self.out_entry.configure(state=s)
        self.out_btn.configure(state=s)

    # ------------------------------------------------------------ lista  EN: list
    def _add(self, paths):
        n = 0
        known = {v["src"] for v in self.items.values()}
        for src, rel in E.find_jpegs(paths, self.recursive.get()):
            if src in known:
                continue
            size = os.path.getsize(src)
            iid = self.tree.insert("", "end", text=rel, values=(human(size), "", "", "", "Vár"))
            self.items[iid] = dict(src=src, rel=rel, result=None)
            n += 1
        if not self.out_dir.get() and paths:
            first = paths[0] if os.path.isdir(paths[0]) else os.path.dirname(paths[0])
            self.out_dir.set(os.path.normpath(first.rstrip("\\/")) + "_comp")
        self.summary.set(f"{len(self.items)} fájl a listán (+{n}).")

    def add_files(self):
        fs = filedialog.askopenfilenames(title="JPEG fájlok", filetypes=[("JPEG", "*.jpg *.jpeg *.jpe *.jfif"), ("Minden", "*.*")])
        if fs:
            self._add(list(fs))

    def add_folder(self):
        d = filedialog.askdirectory(title="Mappa kiválasztása")
        if d:
            self._add([d])

    def clear(self):
        if self.running:
            return
        self.tree.delete(*self.tree.get_children())
        self.items.clear()
        self.summary.set("A lista üres.")

    def pick_out(self):
        d = filedialog.askdirectory(title="Kimeneti mappa")
        if d:
            self.out_dir.set(d)

    # ------------------------------------------------------------ futtatás  EN: running
    def _settings(self) -> E.Settings:
        return E.Settings(ssim_min=float(self.ssim.get()), ssim_p1_min=float(self.p1.get()),
                          encoder=self.encoder.get(), progressive=self.progressive.get(),
                          keep_metadata=self.keep_meta.get(), keep_timestamp=self.keep_time.get())

    def start(self):
        if self.running:
            return
        todo = [iid for iid, v in self.items.items() if v["result"] is None or v["result"].status in ("error", "skipped")]
        if not todo:
            messagebox.showinfo(E.APP_NAME, "Nincs feldolgozandó fájl.")
            return
        inplace = self.out_mode.get() == "inplace"
        if inplace:
            if not messagebox.askyesno(E.APP_NAME, f"{len(todo)} eredeti fájl felülíródik a tömörített változattal.\n"
                                                   "Ez nem vonható vissza. Folytatod?"):
                return
        else:
            out = self.out_dir.get().strip()
            if not out:
                messagebox.showwarning(E.APP_NAME, "Adj meg kimeneti mappát.")
                return
        try:
            settings = self._settings()
        except (tk.TclError, ValueError):
            messagebox.showwarning(E.APP_NAME, "Érvénytelen küszöbérték.")
            return
        jobs = []
        for iid in todo:
            v = self.items[iid]
            dst = v["src"] if inplace else os.path.join(self.out_dir.get().strip(), v["rel"])
            if not inplace and os.path.abspath(dst) == os.path.abspath(v["src"]):
                dst = v["src"]
            jobs.append((iid, v["src"], dst))
            self.tree.set(iid, "status", "Sorban áll")
        self.running = True
        self.stop_flag.clear()
        self.start_btn.configure(state="disabled")
        self.stop_btn.configure(state="normal")
        self.progress.configure(maximum=len(jobs), value=0)
        self.t0 = time.time()
        threading.Thread(target=self._run, args=(jobs, settings, int(self.workers.get())), daemon=True).start()

    def _run(self, jobs, settings, workers):
        try:
            with ProcessPoolExecutor(max_workers=workers) as ex:
                futs = {}
                for iid, src, dst in jobs:
                    futs[ex.submit(E._worker, (src, dst, settings))] = iid
                for f in list(futs):
                    if self.stop_flag.is_set():
                        for g in futs:
                            g.cancel()
                    iid = futs[f]
                    if f.cancelled():
                        self.q.put(("cancel", iid, None))
                        continue
                    try:
                        r = f.result()
                    except Exception as e:  # noqa: BLE001
                        r = E.Result(src="", dst="", status="error", message=str(e))
                    self.q.put(("done", iid, r))
        finally:
            self.q.put(("finished", None, None))

    def stop(self):
        self.stop_flag.set()
        self.stop_btn.configure(state="disabled")
        self.summary.set("Leállítás… (a már futó képek még befejeződnek)")

    def _poll(self):
        try:
            while True:
                kind, iid, r = self.q.get_nowait()
                if kind == "done":
                    self.items[iid]["result"] = r
                    self.items[iid]["dst"] = r.dst
                    tag = r.status if r.status in ("error", "kept") else ""
                    self.tree.item(iid, tags=(tag,))
                    self.tree.set(iid, "orig", human(r.orig_size))
                    if r.status in ("ok", "kept"):
                        self.tree.set(iid, "new", human(r.new_size))
                        self.tree.set(iid, "save", f"{r.saving:.1%}")
                        if r.status == "ok":
                            self.tree.set(iid, "ssim", f"{r.ssim:.4f} / {r.ssim_p1:.3f}")
                            self.tree.set(iid, "enc", short_encoder(r.encoder))
                    txt = STATUS_TEXT.get(r.status, r.status)
                    if r.message and r.status != "ok":
                        txt += f" – {r.message}"
                    self.tree.set(iid, "status", txt)
                    self.progress.step(1)
                    self._update_summary()
                elif kind == "cancel":
                    self.tree.set(iid, "status", "Kihagyva")
                    self.progress.step(1)
                elif kind == "finished":
                    self.running = False
                    self.start_btn.configure(state="normal")
                    self.stop_btn.configure(state="disabled")
                    self._update_summary(final=True)
        except queue.Empty:
            pass
        self.after(100, self._poll)

    def _update_summary(self, final=False):
        rs = [v["result"] for v in self.items.values() if v["result"] and v["result"].status in ("ok", "kept")]
        if not rs:
            return
        o = sum(r.orig_size for r in rs)
        n = sum(r.new_size for r in rs)
        errs = sum(1 for v in self.items.values() if v["result"] and v["result"].status == "error")
        el = time.time() - getattr(self, "t0", time.time())
        s = (f"{len(rs)} kép: {human(o)} → {human(n)}  |  megtakarítás: {human(o - n)} ({1 - n / o:.1%})"
             f"  |  {el:.0f} mp")
        if errs:
            s += f"  |  {errs} hiba"
        if final:
            s = "Kész. " + s
        self.summary.set(s)

    # ------------------------------------------------------------ összehasonlítás  EN: comparison
    def compare_selected(self, _e=None):
        sel = self.tree.selection()
        if not sel:
            messagebox.showinfo(E.APP_NAME, "Jelölj ki egy feldolgozott sort a listában,\n"
                                            "vagy használd az Eszközök → Két tetszőleges kép összehasonlítása menüt.")
            return
        v = self.items.get(sel[0])
        if not v or not v["result"] or v["result"].status != "ok":
            messagebox.showinfo(E.APP_NAME, "Ehhez a sorhoz még nincs tömörített kép.")
            return
        r = v["result"]
        if os.path.abspath(v["src"]) == os.path.abspath(r.dst):
            messagebox.showinfo(E.APP_NAME, "A fájl helyben felül lett írva, nincs mihez hasonlítani.")
            return
        CompareWindow(self, v["src"], r.dst, dict(encoder=short_encoder(r.encoder), ssim=r.ssim))

    def compare_any(self):
        CompareWindow(self)

    # ------------------------------------------------------------ névjegy  EN: about
    def about(self):
        AboutDialog(self)

    def help(self):
        w = getattr(self, "_help_win", None)
        if w is not None and w.winfo_exists():
            w.lift()
            return
        self._help_win = HelpWindow(self)


class HelpWindow(tk.Toplevel):
    """Kereshető súgó ablak (címsorok, felsorolások, parancsok, változásnapló)."""
    # EN: Searchable help window (headings, bullet lists, commands, changelog).

    def __init__(self, master):
        super().__init__(master)
        self.title(f"Segítség – {E.APP_NAME}")
        self.geometry("860x700")
        top = ttk.Frame(self, padding=4)
        top.pack(fill="x")
        ttk.Label(top, text="Keresés:").pack(side="left")
        self.q = tk.StringVar()
        e = ttk.Entry(top, textvariable=self.q, width=30)
        e.pack(side="left", padx=4)
        e.bind("<Return>", lambda ev: self.find())
        ttk.Button(top, text="Következő", command=self.find).pack(side="left")
        ttk.Button(top, text="Bezárás", command=self.destroy).pack(side="right")
        fr = ttk.Frame(self)
        fr.pack(fill="both", expand=True, padx=4, pady=(0, 4))
        t = tk.Text(fr, wrap="word", padx=14, pady=10, font=("Segoe UI", 10), spacing1=2, spacing3=2)
        sb = ttk.Scrollbar(fr, orient="vertical", command=t.yview)
        t.configure(yscrollcommand=sb.set)
        t.pack(side="left", fill="both", expand=True)
        sb.pack(side="right", fill="y")
        t.tag_configure("h1", font=("Segoe UI", 16, "bold"), foreground="#1f3b5c", spacing3=8)
        t.tag_configure("h2", font=("Segoe UI", 12, "bold"), foreground="#1f4e79", spacing1=12, spacing3=4)
        t.tag_configure("li", lmargin1=12, lmargin2=26)
        t.tag_configure("code", font=("Consolas", 10), background="#f0f0f0", lmargin1=24, lmargin2=24)
        t.tag_configure("foot", font=("Segoe UI", 9), foreground="#666666", spacing1=14)
        t.tag_configure("hit", background="#ffe680")
        for line in HELP.strip("\n").splitlines():
            if line.startswith("# "):
                t.insert("end", line[2:] + "\n", "h1")
            elif line.startswith("## "):
                t.insert("end", line[3:] + "\n", "h2")
            elif line.startswith("- "):
                t.insert("end", "•  " + line[2:] + "\n", "li")
            elif line.startswith("  "):
                t.insert("end", line.strip() + "\n", "code")
            else:
                t.insert("end", line + "\n")
        t.insert("end", "Változások\n", "h2")
        for ver, txt in CHANGELOG:
            t.insert("end", f"•  v{ver}: {txt}\n", "li")
        t.insert("end", f"{E.APP_NAME} {E.VERSION} ({E.BUILD_DATE}) · © 2026 {E.AUTHOR} · {E.COMPANY} · {E.COUNTRY}\n", "foot")
        t.configure(state="disabled")
        self.text, self.pos = t, "1.0"
        self.bind("<Escape>", lambda ev: self.destroy())
        e.focus_set()

    def find(self):
        q = self.q.get().strip()
        t = self.text
        t.tag_remove("hit", "1.0", "end")
        if not q:
            return
        idx = t.search(q, self.pos, nocase=True, stopindex="end") or t.search(q, "1.0", nocase=True, stopindex="end")
        if idx:
            end = f"{idx}+{len(q)}c"
            t.tag_add("hit", idx, end)
            t.see(idx)
            self.pos = end


class AboutDialog(tk.Toplevel):
    def __init__(self, master):
        super().__init__(master)
        self.title(f"Névjegy – {E.APP_NAME}")
        self.resizable(False, False)
        self.transient(master)
        bg = "#ffffff"
        self.configure(bg=bg)
        head = tk.Frame(self, bg="#1f3b5c")
        head.pack(fill="x")
        tk.Label(head, text=E.APP_NAME, font=("Segoe UI", 22, "bold"), fg="white", bg="#1f3b5c").pack(padx=24, pady=(18, 0), anchor="w")
        tk.Label(head, text="Észlelés-alapú JPEG újratömörítő", font=("Segoe UI", 11), fg="#cfe0f5", bg="#1f3b5c") \
            .pack(padx=24, pady=(0, 16), anchor="w")
        body = tk.Frame(self, bg=bg)
        body.pack(fill="both", padx=24, pady=14)
        rows = [
            ("Verzió", E.VERSION),
            ("Dátum", E.BUILD_DATE),
            ("Készítette", f"{E.AUTHOR} (AI segítségével)"),
            ("Cég", E.COMPANY),
            ("Ország", E.COUNTRY),
        ]
        for i, (k, v) in enumerate(rows):
            tk.Label(body, text=k + ":", font=("Segoe UI", 10, "bold"), bg=bg, anchor="w").grid(row=i, column=0, sticky="w", pady=1)
            tk.Label(body, text=v, font=("Segoe UI", 10), bg=bg, anchor="w").grid(row=i, column=1, sticky="w", padx=10, pady=1)
        desc = ("A képeket úgy tömöríti újra, hogy szemmel ne lássék különbség, a fájl mégis kisebb legyen. "
                "Képenként megkeresi a legerősebb még elfogadható tömörítést (SSIM-alapú minőségmérés).")
        tk.Label(body, text=desc, font=("Segoe UI", 9), bg=bg, wraplength=420, justify="left") \
            .grid(row=len(rows), column=0, columnspan=2, sticky="w", pady=(12, 6))
        comp = ("Kódolók:  Q-Tune (saját, libjpeg-turbo alapon)  •  jpegli (Google, libjxl – BSD licenc)\n"
                f"Összetevők:  Python {platform.python_version()}  •  Pillow {PIL.__version__}  •  "
                f"NumPy {numpy.__version__}  •  SciPy {scipy.__version__}")
        tk.Label(body, text=comp, font=("Segoe UI", 8), fg="#555555", bg=bg, justify="left") \
            .grid(row=len(rows) + 1, column=0, columnspan=2, sticky="w")
        foot = tk.Frame(self, bg="#f0f0f0")
        foot.pack(fill="x")
        tk.Label(foot, text=f"Hungary · By {E.AUTHOR} (AI segítségével) | © 2026", font=("Segoe UI", 9),
                 fg="#333333", bg="#f0f0f0").pack(side="left", padx=24, pady=10)
        ttk.Button(foot, text="OK", command=self.destroy, width=10).pack(side="right", padx=16, pady=8)
        self.bind("<Escape>", lambda e: self.destroy())
        self.bind("<Return>", lambda e: self.destroy())
        self.update_idletasks()
        x = master.winfo_rootx() + (master.winfo_width() - self.winfo_width()) // 2
        y = master.winfo_rooty() + (master.winfo_height() - self.winfo_height()) // 3
        self.geometry(f"+{max(x, 0)}+{max(y, 0)}")
        self.grab_set()
        self.focus_set()


def run_batch(argv) -> int:
    """Parancssoros mód GUI nélkül:
    PicSaveComp.exe --batch BEMENET [BEMENET…] --out KIMENETI_MAPPA [--preset Normál] [--encoder auto|qtune|jpegli] [--log naplo.txt]
    EN: Command-line mode without GUI (same arguments as above).
    """
    import argparse
    ap = argparse.ArgumentParser(prog=E.APP_NAME, add_help=False)
    ap.add_argument("--batch", action="store_true")
    ap.add_argument("inputs", nargs="+")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preset", default=E.DEFAULT_PRESET)
    ap.add_argument("--encoder", default="auto", choices=("auto", "qtune", "jpegli"))
    ap.add_argument("--workers", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--log")
    a = ap.parse_args(argv)
    enc = {"auto": E.ENCODER_AUTO if E.find_cjpegli() else E.ENCODER_BUILTIN,
           "qtune": E.ENCODER_BUILTIN, "jpegli": E.ENCODER_JPEGLI}[a.encoder]
    st = E.Settings(*E.PRESETS[a.preset], encoder=enc)
    jobs = [(src, os.path.join(a.out, rel), st) for src, rel in E.find_jpegs(a.inputs, True)]
    lines = [f"{E.APP_NAME} {E.VERSION} – {len(jobs)} fájl, {a.preset}, {enc}"]
    o = n = 0
    with ProcessPoolExecutor(max_workers=a.workers) as ex:
        for r in ex.map(E._worker, jobs):
            if r.status in ("ok", "kept"):
                o += r.orig_size
                n += r.new_size
            lines.append(f"{r.status:<7} {short_encoder(r.encoder):<7} {r.orig_size:>10} -> {r.new_size:>10}  "
                         f"{r.saving:6.1%}  {r.src}  {r.message}")
    lines.append(f"Összesen: {human(o)} -> {human(n)}  ({1 - n / o if o else 0:.1%} megtakarítás)")
    text = "\n".join(lines)
    if a.log:
        with open(a.log, "w", encoding="utf-8") as f:
            f.write(text + "\n")
    if sys.stdout:
        print(text)
    return 0


def main():
    multiprocessing.freeze_support()
    if "--batch" in sys.argv[1:]:
        raise SystemExit(run_batch(sys.argv[1:]))
    App().mainloop()


if __name__ == "__main__":
    main()
