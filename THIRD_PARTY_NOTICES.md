# Harmadik fél összetevői / Third-party components

## Minden változat / All builds

| Összetevő / Component | Hol / Where | Licenc / License |
|---|---|---|
| **jpegli** (`cjpegli.exe`, libjxl v0.11.2) | `python/bin/`, `csharp/bin_tools/`, `cpp/bin_tools/`, a kiadásokban / in releases: `bin/` | BSD-3-Clause, © the JPEG XL Project Authors – <https://github.com/libjxl/libjxl> |
| a libjxl által használt könyvtárak / libraries used by libjxl (brotli, giflib, highway, libjpeg-turbo, libpng, libwebp, sjpeg, skcms, zlib) | ugyanott / same place | lásd a mellékelt `LICENSE.*` fájlokat / see the bundled `LICENSE.*` files |

A `cjpegli.exe` változatlanul, külön programként fut; a PicSaveComp parancssorból hívja.
`cjpegli.exe` is shipped unmodified and runs as a separate process.

## Csak a Python változat / Python build only

| Összetevő / Component | Licenc / License |
|---|---|
| Python 3.14 futtatókörnyezet / runtime | PSF License |
| Pillow | MIT-CMU (HPND) |
| NumPy | BSD-3-Clause |
| SciPy | BSD-3-Clause |
| Tcl/Tk (tkinter) | BSD-style (Tcl/Tk license) |
| PyInstaller bootloader | GPL-2.0 with bootloader exception (a csomagolt programra nem terjed ki / does not apply to the packaged program) |

A licencszövegek a Python kiadás `licenses/` mappájában vannak.
The license texts are in the `licenses/` folder of the Python release.

## Védjegyek / Trademarks

A JPEGmini a tulajdonosának védjegye. Ez a projekt nem áll kapcsolatban vele; az összehasonlítás saját mérés.
JPEGmini is a trademark of its owner. This project is not affiliated with it; the comparison is our own measurement.
