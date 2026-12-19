// Súgó szöveg és változásnapló.
// Jelölés: "# " főcím, "## " alcím, "- " felsorolás, "  " behúzott sor/parancs, más: sima szöveg.
// FONTOS: ide csak felhasználói információ kerül – a módszer belső részletei a FEJLESZTOI_JEGYZET.md-ben vannak.
// EN: Help text and changelog (shown in the program, Hungarian only).
//     Markup: "# " title, "## " subtitle, "- " bullet, "  " indented line/command, anything else: plain text.
//     IMPORTANT: user-facing information only.
#pragma once

namespace psc::ui {

inline const wchar_t* const kHelpText = LR"HELP(
# PicSaveComp – Segítség

A PicSaveComp JPEG képeket tömörít újra úgy, hogy szemmel ne lássék különbség, a fájl mégis kisebb legyen. Képenként külön megkeresi, mennyi tömörítést „bír el” a kép: egy finom részletekben gazdag fotó kevesebbet, egy sima, egyszínű területekből álló kép többet.

## Gyors kezdés
- 1. Fájl → Fájlok hozzáadása… (Ctrl+O) vagy Mappa hozzáadása… – vagy egyszerűen húzd a fájlokat/mappákat az ablakra.
- 2. Válaszd ki a kimenetet: külön mappába, vagy az eredetik felülírása.
- 3. Hagyd az Erősséget „Normál”-on, a Kódolót „Automatikus”-on.
- 4. Indítás. A lista soronként mutatja az új méretet és a megtakarítást, alul az összesítést.
- 5. Dupla kattintás egy kész sorra: összehasonlító ablak.

## Kimenet
- Külön mappába: az eredeti fájlok érintetlenek maradnak, a mappaszerkezet megmarad. Alapból a forrásmappa mellé „…_comp” nevű mappát ajánl a program.
- Eredeti fájlok felülírása: a tömörített változat a helyére kerül. Ez nem vonható vissza – előtte a program rákérdez.
- Ha egy képen nem nyerhető legalább 1%, vagy a minőség nem tartható, az eredeti fájl változatlanul kerül a kimenetbe („Eredeti marad”).

## Erősség
- Óvatos: a legkisebb kockázat, kicsit kisebb megtakarítás. Archiváláshoz, nyomtatáshoz.
- Normál: ajánlott. Szemmel nem látható különbség, jó megtakarítás.
- Erős: nagyobb megtakarítás; nagyítva, éles határoknál már észrevehető lehet a különbség. Webre, megosztáshoz.
- Egyéni: a két minőségi küszöb kézzel állítható.
A két küszöb jelentése: „SSIM min.” a kép egészére vonatkozó hasonlóság az eredetihez (1,000 = azonos); „Legrosszabb 1% csempe min.” azt figyeli, hogy a kép egyetlen kis része se romoljon el feltűnően. Mindkettőnek teljesülnie kell.

## Kódolók
- Automatikus (ajánlott): mindkét kódolót kipróbálja, és a kisebb eredményt tartja meg. Kb. kétszer annyi ideig tart.
- Q-Tune: saját fejlesztésű kódoló. A már korábban tömörített képeken (pl. közösségi oldalakról letöltött fotók) általában ez a jobb.
- jpegli: a Google által fejlesztett, nyílt forrású JPEG-kódoló. A jó minőségű, nagy felbontású képeken általában ez a jobb.
A lista „Kódoló” oszlopa mutatja, melyik kódoló eredménye került a kimenetbe.

## Összehasonlító ablak
Megnyitás: dupla kattintás egy kész sorra, az „Összehasonlítás” gomb, vagy Eszközök menü.
- Felül: mindkét kép neve, felbontása és mérete; középen a megtakarítás %-ban és KB/MB-ban.
- A két kép szinkronban nagyít és mozog: görgő = nagyítás a kurzor felé, húzás = mozgatás.
- Nézetek: Egymás mellett; Osztott (húzható választóvonal egy képen); Különbség (tízszeresre erősítve mutatja, hol változott a kép – a fekete a változatlan).
- Gombok: Illesztés, 1:1, 2×, 4×, −, +.
- Billentyűk:
  F = illesztés   1 = 100%   + / − = nagyítás   Szóköz = nézetváltás   Esc = bezárás
- Az állapotsor mutatja a kurzor alatti pixel színét mindkét képen.
- Eszközök → Két tetszőleges kép összehasonlítása: bármely két kép összevethető.

## Mi marad meg a képből?
- Felbontás, színalmintavételezés: változatlan.
- EXIF (fényképezőgép, dátum, GPS, tájolás), ICC színprofil, XMP, Photoshop-adatok: megmaradnak.
- A fájl dátuma: megmarad (kikapcsolható).
- Progresszív JPEG: alapból bekapcsolva (fokozatosan betöltődő, általában kisebb fájl).

## Parancssoros mód
Grafikus felület nélkül, például ütemezett feladathoz:
  PicSaveComp.exe --batch "D:\Képek" --out "D:\Képek_comp"
További kapcsolók:
  --preset Óvatos|Normál|Erős      --encoder auto|qtune|jpegli
  --workers N (párhuzamos szálak)   --log naplo.txt
A naplóba soronként kerül az eredmény és a végén az összesítés.

## Sebesség
- A program a processzor összes magját használja (Párhuzamos szálak). Egy 12 MP-es fotó Automatikus módban néhány másodperc, egy 4K kép kb. 5–10 másodperc.
- Ha közben dolgozni is szeretnél a gépen, csökkentsd a párhuzamos szálak számát.
- Leállítás: a már futó képek még befejeződnek, a többi kimarad (Kihagyva). Újraindításkor csak a hátralévők és a hibásak futnak le újra.

## Gyakori kérdések
- Miért „Eredeti marad” egy kép? A kép már annyira tömörített, hogy további megtakarítás csak látható romlással járna, vagy 1%-nál kevesebb lenne.
- Lehet ugyanazt a képet többször tömöríteni? Lehet, de a második kör már alig hoz valamit; a kimenetet ne használd újra bemenetként.
- PNG, HEIC, WebP? Jelenleg csak JPEG.
- Hiba „nem támogatott színmód”: nyomdai CMYK JPEG-eket a program kihagy.
- Kell telepíteni valamit? Nem. A program egyetlen exe fájl; a jpegli kódoló a mellette lévő bin mappában van.
)HELP";

struct ChangelogEntry { const wchar_t* ver; const wchar_t* text; };
inline const ChangelogEntry kChangelog[] = {
    {L"1.2 (C++)", L"C++ változat: egyetlen kis exe, futtatókörnyezet nélkül; gyorsabb saját kódoló; fájlok/mappák behúzása az ablakra."},
    {L"1.2", L"Súgó ablak (F1), parancssoros mód (--batch), lefordított exe kiadás."},
    {L"1.1", L"jpegli kódoló és Automatikus mód; saját kódoló neve: Q-Tune; új összehasonlító ablak (szinkron nagyítás/mozgatás, osztott és különbség nézet); Névjegy; Kódoló oszlop."},
    {L"1.0", L"Első változat: Q-Tune újratömörítés, előbeállítások, metaadat-megőrzés, kötegelt feldolgozás."},
};

}  // namespace psc::ui
