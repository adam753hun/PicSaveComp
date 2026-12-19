# PicSaveComp

**Verzió 1.2 (C#) · © 2026 Sarkament Ádám · Dreament · Hungary**

A PicSaveComp JPEG képeket tömörít újra úgy, hogy szemmel ne lássék különbség, a fájl mégis kisebb legyen. Képenként külön megkeresi, mennyi tömörítést bír el az adott kép.

## Indítás

Dupla kattintás a **`PicSaveComp.exe`** fájlra. Telepíteni nem kell: a program a Windows részét képező .NET Framework 4.8-on fut (Windows 10 / 11).

## Használat röviden

1. **Fájl → Fájlok hozzáadása…** vagy **Mappa hozzáadása…**, vagy húzd a képeket a listára.
2. Válaszd ki a kimenetet: külön mappába (ajánlott), vagy az eredetik felülírása.
3. Az **Erősség** maradhat „Normál”-on, a **Kódoló** „Automatikus”-on.
4. **Indítás**. A lista soronként mutatja a megtakarítást.
5. Dupla kattintás egy kész sorra: **összehasonlító ablak** szinkron nagyítással.

Részletes leírás a programban: **Súgó → Segítség (F1)**.

## Tudnivalók

- Az EXIF, ICC színprofil, XMP adatok és a fájl dátuma megmaradnak.
- Ha egy képen nem nyerhető legalább 1%, az eredeti változatlanul kerül a kimenetbe.
- Csak JPEG fájlokat dolgoz fel; nyomdai CMYK JPEG-eket kihagy.
- A `bin` mappát ne töröld: a jpegli kódoló található benne.

## Parancssoros mód

```
PicSaveComp.exe --batch "D:\Képek" --out "D:\Képek_comp" [--preset Óvatos|Normál|Erős] [--encoder auto|qtune|jpegli] [--workers N] [--log naplo.txt]
```

## Harmadik fél összetevői

- **jpegli** (`bin\cjpegli.exe`): a libjxl projekt része, © the JPEG XL Project Authors, BSD-3-Clause licenc. A licencfájlok a `bin` mappában vannak.
