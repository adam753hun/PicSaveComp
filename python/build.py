"""PicSaveComp – kiadási build: Cython (.pyd) + PyInstaller (exe).

Használat:  python build.py

Eredmény:   dist\\PicSaveComp\\PicSaveComp.exe  (+ futtatókörnyezet, .pyd modulok, bin\\cjpegli.exe)
A kiadott mappában nincs .py forráskód: a három programmodul C-re fordított,
gépi kódú .pyd kiterjesztés.

EN: Release build: Cython (.pyd) + PyInstaller (exe).
Usage:  python build.py
Result: dist\\PicSaveComp\\PicSaveComp.exe (+ runtime, .pyd modules, bin\\cjpegli.exe)
The released folder contains no .py source: the program modules are compiled
to C and shipped as native .pyd extensions.
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(ROOT, "build")
CY = os.path.join(BUILD, "cy")
DIST = os.path.join(ROOT, "dist")
MODULES = ["picsavecomp_engine", "picsavecomp_gui", "compare_window", "picsavecomp_help"]
APP = "PicSaveComp"

sys.path.insert(0, ROOT)
import picsavecomp_engine as E  # noqa: E402  (verzió, szerző)  EN: (version, author)

HIDDEN = [
    "numpy", "scipy", "scipy.ndimage", "scipy.ndimage._filters",
    "PIL", "PIL.Image", "PIL.ImageTk", "PIL.ImageChops", "PIL.JpegImagePlugin", "PIL.ImageGrab",
    "tkinter", "tkinter.ttk", "tkinter.filedialog", "tkinter.messagebox",
    "concurrent.futures", "concurrent.futures.process", "multiprocessing", "multiprocessing.pool",
    "subprocess", "tempfile", "dataclasses", "platform", "queue", "threading", "struct", "shutil", "io",
]


def run(cmd, **kw):
    print(">", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True, **kw)


def step_cython():
    shutil.rmtree(CY, ignore_errors=True)
    os.makedirs(CY)
    for m in MODULES:
        shutil.copy2(os.path.join(ROOT, m + ".py"), CY)
    setup = os.path.join(CY, "setup_cy.py")
    with open(setup, "w", encoding="utf-8") as f:
        f.write(
            "from setuptools import setup\n"
            "from Cython.Build import cythonize\n"
            f"setup(ext_modules=cythonize({[m + '.py' for m in MODULES]!r}, "
            "compiler_directives={'language_level': 3, 'binding': True, 'embedsignature': False}, quiet=True))\n")
    run([sys.executable, "setup_cy.py", "build_ext", "--inplace"], cwd=CY)
    # a .py és .c forrás ne kerülhessen a csomagba
    # EN: the .py and .c sources must never end up in the package
    for m in MODULES:
        for ext in (".py", ".c"):
            p = os.path.join(CY, m + ext)
            if os.path.exists(p):
                os.remove(p)
    pyds = [f for f in os.listdir(CY) if f.endswith(".pyd")]
    print("pyd:", pyds)
    assert len(pyds) == len(MODULES), "nem minden modul fordult le"


def step_icon():
    from PIL import Image, ImageDraw, ImageFont
    size = 256
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((8, 8, size - 8, size - 8), radius=48, fill=(31, 59, 92, 255))
    d.rounded_rectangle((8, 150, size - 8, size - 8), radius=48, fill=(224, 160, 48, 255))
    d.rectangle((8, 150, size - 8, 190), fill=(224, 160, 48, 255))
    try:
        font = ImageFont.truetype("segoeuib.ttf", 110)
        small = ImageFont.truetype("segoeuib.ttf", 46)
    except OSError:
        font = small = ImageFont.load_default()
    d.text((size / 2, 92), "PS", font=font, fill="white", anchor="mm")
    d.text((size / 2, 200), "COMP", font=small, fill=(31, 59, 92, 255), anchor="mm")
    p = os.path.join(BUILD, "icon.ico")
    im.save(p, sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    return p


def step_version_file():
    v = [int(x) for x in E.VERSION.split(".")] + [0] * 4
    vt = tuple(v[:4])
    txt = f"""VSVersionInfo(
  ffi=FixedFileInfo(filevers={vt}, prodvers={vt}, mask=0x3f, flags=0x0, OS=0x40004, fileType=0x1, subtype=0x0, date=(0, 0)),
  kids=[
    StringFileInfo([StringTable('040E04B0', [
      StringStruct('CompanyName', '{E.COMPANY}'),
      StringStruct('FileDescription', '{APP} – észlelés-alapú JPEG újratömörítő'),
      StringStruct('FileVersion', '{E.VERSION}'),
      StringStruct('InternalName', '{APP}'),
      StringStruct('LegalCopyright', '© 2026 {E.AUTHOR} – {E.COUNTRY}'),
      StringStruct('OriginalFilename', '{APP}.exe'),
      StringStruct('ProductName', '{APP}'),
      StringStruct('ProductVersion', '{E.VERSION}')])]),
    VarFileInfo([VarStruct('Translation', [0x040E, 1200])])
  ]
)
"""
    p = os.path.join(BUILD, "version.txt")
    with open(p, "w", encoding="utf-8") as f:
        f.write(txt)
    return p


def step_pyinstaller(icon, verfile):
    launcher = os.path.join(BUILD, f"{APP}.py")
    with open(launcher, "w", encoding="utf-8") as f:
        f.write("import multiprocessing\n"
                "if __name__ == '__main__':\n"
                "    multiprocessing.freeze_support()\n"
                "    import picsavecomp_gui\n"
                "    picsavecomp_gui.main()\n")
    cmd = [sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean", "--windowed",
           "--name", APP, "--icon", icon, "--version-file", verfile,
           "--paths", CY, "--distpath", os.path.join(BUILD, "dist_tmp"), "--workpath", os.path.join(BUILD, "pyi"),
           "--specpath", BUILD,
           "--exclude-module", "torch", "--exclude-module", "torchvision", "--exclude-module", "torchaudio",
           "--exclude-module", "matplotlib", "--exclude-module", "pandas", "--exclude-module", "IPython",
           "--exclude-module", "Cython", "--exclude-module", "PyInstaller"]
    for m in MODULES:
        cmd += ["--hidden-import", m]
    for h in HIDDEN:
        cmd += ["--hidden-import", h]
    cmd.append(launcher)
    run(cmd)


def _replace_contents(src, dst):
    """A dst mappa TARTALMÁT cseréli src-re. Magát a mappát nem törli, így akkor is
    működik, ha nyitva van az Intézőben (a mappa törlése ilyenkor PermissionError)."""
    # EN: Replaces the CONTENTS of dst with src. The folder itself is not deleted, so this
    #     also works while it is open in Explorer (deleting it would raise PermissionError).
    import time
    os.makedirs(dst, exist_ok=True)
    for name in os.listdir(dst):
        p = os.path.join(dst, name)
        for attempt in range(5):
            try:
                if os.path.isdir(p):
                    shutil.rmtree(p)
                else:
                    os.remove(p)
                break
            except PermissionError:
                if attempt == 4:
                    raise SystemExit(f"HIBA: nem törölhető (fut a program, vagy fogja valami?): {p}")
                time.sleep(1.5)
    shutil.copytree(src, dst, dirs_exist_ok=True)


def step_finish():
    out = os.path.join(DIST, APP)
    _replace_contents(os.path.join(BUILD, "dist_tmp", APP), out)
    # cjpegli + licencek az exe mellé (a motor itt keresi: <exe mappa>\bin\cjpegli.exe)
    # EN: cjpegli + licenses next to the exe (the engine looks for <exe folder>\bin\cjpegli.exe)
    src_bin = os.path.join(ROOT, "bin")
    if os.path.isdir(src_bin):
        shutil.copytree(src_bin, os.path.join(out, "bin"), dirs_exist_ok=True)
    # a kiadásba a felhasználói README kerül (a fejlesztői README.md és FEJLESZTOI_JEGYZET.md NEM)
    # EN: the release gets the user README (not the developer notes)
    shutil.copy2(os.path.join(ROOT, "README_kiadas.md"), os.path.join(out, "README.md"))
    leaked = []
    for d, _, files in os.walk(out):
        for f in files:
            if f.split(".")[0] in MODULES and f.endswith((".py", ".pyc", ".c")):
                leaked.append(os.path.join(d, f))
    if leaked:
        raise SystemExit(f"HIBA: forrásfájl került a csomagba: {leaked}")
    total = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(out) for f in fs)
    print(f"\nKész: {os.path.join(out, APP + '.exe')}   ({total / 1e6:.0f} MB összesen)")


if __name__ == "__main__":
    os.makedirs(BUILD, exist_ok=True)
    step_cython()
    icon = step_icon()
    ver = step_version_file()
    step_pyinstaller(icon, ver)
    step_finish()
