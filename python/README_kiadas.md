# PicSaveComp

**Észlelés-alapú JPEG újratömörítő** – kisebb fájlok, szemmel látható minőségromlás nélkül.

Verzió 1.2 · © 2026 Sarkament Ádám · Dreament · Hungary

---

## Indítás

Dupla kattintás a **`PicSaveComp.exe`**-re. Telepíteni nem kell, Python sem kell.
A mappát egyben kell tartani (`_internal` és `bin` mappa az exe mellett).

## Használat röviden

1. **Fájlok hozzáadása** vagy **Mappa hozzáadása** (almappákkal együtt is).
2. **Kimenet**: külön mappába (a mappaszerkezet megmarad), vagy az eredeti fájlok felülírása.
3. **Erősség**: Óvatos / Normál / Erős / Egyéni.
4. **Kódoló**: Automatikus (ajánlott), Q-Tune vagy jpegli.
5. **Indítás**. A lista mutatja az új méretet és a megtakarítást.
6. **Összehasonlítás**: dupla kattintás egy kész sorra – az eredeti és a tömörített kép
   szinkronban nagyítható és mozgatható.

Részletes leírás a programban: **Súgó → Segítség (F1)**.

## Tudnivalók

- A program képenként megkeresi a legerősebb még látatlan tömörítést.
  Ha egy képen nem nyerhető legalább 1%, az eredeti változatlanul kerül a kimenetbe.
- Az EXIF, a színprofil (ICC), az XMP-adatok és a fájl dátuma megmarad.
- A felbontás nem változik.
- Csak JPEG fájlokat dolgoz fel (RGB és szürkeárnyalatos).

## Parancssoros mód

    PicSaveComp.exe --batch "D:\Képek" --out "D:\Képek_comp" [--preset Normál] [--encoder auto|qtune|jpegli] [--log naplo.txt]

## Rendszerkövetelmény

Windows 10 / 11, 64 bites.

## Harmadik fél összetevői

- **jpegli** kódoló (`bin\cjpegli.exe`) – a libjxl projekt része, BSD licenc (`bin\LICENSE.*`).
- Python, Pillow, NumPy, SciPy – nyílt forrású könyvtárak a saját licencük szerint.
