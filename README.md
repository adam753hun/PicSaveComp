# PicSaveComp

**Észlelés-alapú JPEG újratömörítő Windowsra** · *Perception-based JPEG recompressor for Windows*

Verzió / Version **1.2** · © 2026 Sarkament Ádám · Dreament · Hungary

[Magyar](#magyar) · [English](#english)

---

## Képernyőképek / Screenshots

<p align="center">
  <img src="img_0.jpg" alt="PicSaveComp 1.2 főablak / main window" width="900">
</p>

<p align="center"><em>Egyszerű, hordozható kezelőfelület kötegelt JPEG-feldolgozáshoz. / Simple portable interface for batch JPEG processing.</em></p>

### Vizuális összehasonlítás / Visual comparison

Az eredeti és a feldolgozott kép egymás mellett, osztott vagy felerősített különbségnézetben is ellenőrizhető, szinkronizált nagyítással.

The original and processed images can be inspected side by side, in split view or with an amplified difference display, using synchronized zoom.

<p align="center">
  <img src="img_3.jpg" alt="PicSaveComp eredeti és feldolgozott kép összehasonlítása / original and processed image comparison" width="900">
</p>

<details>
<summary><strong>További összehasonlító nézetek / More comparison views</strong></summary>

<br>

<p align="center">
  <img src="img_1.jpg" alt="PicSaveComp összehasonlító nézet / comparison view" width="900">
</p>

<p align="center">
  <img src="img_2.jpg" alt="PicSaveComp különbség- és részletvizsgálat / difference and detail inspection" width="900">
</p>

</details>

---

## Magyar

A PicSaveComp úgy tömöríti újra a JPEG képeket, hogy szemmel ne látsszon különbség, a fájl mégis kisebb legyen. Képenként külön megkeresi, mennyi tömörítést bír el az adott kép.

### Tudnivalók

- **Két eljárás:** a saját **Q-Tune** és a Google **jpegli**. Automatikus módban mindkettőt kipróbálja, és a kisebb eredményt tartja meg.
- **Minőségőr:** a képet a tömörítés közben méri (SSIM, és a legrosszabb részletek külön is), így helyi romlás sem csúszhat át.
- **Ha nem éri meg** (1%-nál kisebb nyereség), az eredeti fájl változatlanul marad.
- **Megmarad:** EXIF, ICC színprofil, XMP és a fájl dátuma.
- **Összehasonlító ablak:** egymás mellett, osztott és különbség nézet, szinkron nagyítással.
- **Parancssoros mód** kötegelt feldolgozáshoz.
- ⚠️ Ez is **veszteséges** tömörítés: fontos képeknél ne írd felül az eredetit, inkább külön mappába ments.

### Letöltés

A [Releases](../../releases) oldalon három, egyformán működő változat van:

| Csomag | Méret | Megjegyzés |
|---|---|---|
| `PicSaveComp-1.2-CPP-win64.zip` | 2,5 MB | **ajánlott**, a leggyorsabb, nem kell hozzá semmi |
| `PicSaveComp-1.2-CSharp-win.zip` | 2,3 MB | .NET Framework 4.8 (a Windows 10/11 része) |
| `PicSaveComp-1.2-Python-win64.zip` | 62 MB | az eredeti, Pythonban írt változat, beépített futtatókörnyezettel |

Kicsomagolás után a `PicSaveComp.exe` indítható. Telepíteni nem kell. A `bin` mappát hagyd mellette, abban van a jpegli.

### Eredmények

299 vegyes JPEG fotón, „Normál” erősséggel. A megtakarítás az eredeti mérethez képest értendő:

| | JPEGmini | Python | C# | C++ |
|---|---|---|---|---|
| Q-Tune | – | 20,2% | 19,7% | 19,7% |
| jpegli | – | 24,1% | 23,8% | 23,8% |
| **Automatikus** | 19,0% | **25,8%** | **25,7%** | **25,7%** |

Sebesség (AMD Ryzen 5 5600X, 6 mag / 12 szál):

| Feladat | Python | C# | C++ |
|---|---|---|---|
| 1 db 4K kép, Q-Tune, 1 szál | 8,7 mp | 3,9 mp | **2,5 mp** |
| 38 kép, Automatikus, minden mag | 76 mp | 78 mp | **40 mp** |

### Miért három nyelv?

A program Pythonban született, aztán átírtam C#-ra és C++-ra. Mindhárom ugyanazt az eljárást használja és ugyanazt az eredményt adja, csak a sebességük és a méretük más. A C++ változat a leggyorsabb és a legkisebb.

### Fordítás forrásból

| Mappa | Kell hozzá | Parancs |
|---|---|---|
| `python/` | Python 3 (3.14-gyel tesztelve), `pip install -r requirements.txt` | futtatás: `python picsavecomp_gui.py` · kiadás: `pip install cython pyinstaller`, majd `python build.py` (MSVC is kell) |
| `csharp/` | .NET SDK + .NET Framework 4.8 Developer Pack | `powershell -ExecutionPolicy Bypass -File build.ps1` |
| `cpp/` | Visual Studio 2022+ („Asztali fejlesztés C++ nyelven”) | `build.bat` |

A kész program mindhárom esetben a `dist\PicSaveComp\` mappába kerül.

### Parancssor

```
PicSaveComp.exe --batch "D:\Képek" --out "D:\Képek_comp" [--preset Óvatos|Normál|Erős] [--encoder auto|qtune|jpegli] [--workers N] [--log naplo.txt]
```

---

## English

PicSaveComp recompresses JPEG images so that the difference cannot be seen, yet the file gets smaller. It finds, for every image separately, how much compression that image can take.

### Highlights

- **Two encoders:** the built-in **Q-Tune** and Google's **jpegli**. Automatic mode tries both and keeps the smaller result.
- **Quality guard:** every candidate is measured (SSIM, plus the worst local tiles separately), so local damage cannot slip through.
- **Not worth it?** If the gain would be under 1%, the original file is kept unchanged.
- **Preserved:** EXIF, ICC colour profile, XMP and the file date.
- **Compare window:** side-by-side, split and difference views with synchronized zoom.
- **Command-line mode** for batch processing.
- ⚠️ This is still **lossy** compression: don't overwrite important originals, save to a separate folder instead.
- The user interface is in **Hungarian**.

### Download

Three equivalent builds are on the [Releases](../../releases) page. The **C++ build** (2.5 MB, no dependencies) is recommended. The C# build needs .NET Framework 4.8 (part of Windows 10/11). The Python build (62 MB) bundles its own runtime. Unzip and run `PicSaveComp.exe`, no installation needed. Keep the `bin` folder next to it: it contains jpegli.

### Results

On 299 mixed JPEG photos, preset “Normál”, the Automatic mode saved **25.7%** (JPEGmini: 19.0%). A 4K image takes 2.5 s with the C++ build on one thread of a Ryzen 5 5600X. The tables are in the Hungarian section above.

### Building from source

- `python/`: Python 3 (tested with 3.14), `pip install -r requirements.txt`, run `python picsavecomp_gui.py`. Release: `pip install cython pyinstaller`, then `python build.py` (needs MSVC).
- `csharp/`: .NET SDK + .NET Framework 4.8 Developer Pack → `build.ps1`.
- `cpp/`: Visual Studio 2022+ with the C++ desktop workload → `build.bat`.

Comments in the source code are in Hungarian and English.

---

## Harmadik fél / Third party

`bin/cjpegli.exe` comes from the [libjxl](https://github.com/libjxl/libjxl) project (v0.11.2), © the JPEG XL Project Authors, BSD-3-Clause. Its license files are next to it. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

JPEGmini is a trademark of its owner. This project is not affiliated with or endorsed by it; the comparison is our own measurement.

## Készítő / Author

Sarkament Ádám · Dreament · Hungary, AI segítségével / with AI assistance.

## Licenc / License

[MIT](LICENSE) – szabadon felhasználható, a szerzői jogi sor megtartásával. A mellékelt külső összetevőkre a saját licencük vonatkozik.
Free to use, keeping the copyright notice. Bundled third-party components keep their own licenses.
