// Fejlesztői ellenőrzés (csak "build.bat uishot"): ablakok képernyőképe PNG-be, valódi feldolgozással.
// PicSaveComp.exe --uishot KIMENETI_MAPPA BEMENETI_MAPPA ÁTMENETI_KIMENET
// EN: Developer check (only "build.bat uishot"): window screenshots to PNG, with real processing.
//     Usage: PicSaveComp.exe --uishot OUTPUT_FOLDER INPUT_FOLDER TEMP_OUTPUT
#ifdef PSC_UISHOT
#include "ui.h"
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace psc::ui {
HWND CreateMainWindow();
HWND CreateCompare(HWND owner, const std::wstring& a, const std::wstring& b, bool hasInfo, const std::wstring& enc, double ssim);
void CompareSetMode(HWND h, int m);
void DebugAddAndStart(const std::vector<std::wstring>& paths, const std::wstring& out);
bool DebugRunning();
void DebugSelectFirst();
}

using namespace psc;
using namespace psc::ui;

static void Pump(int ms) {
    ULONGLONG end = GetTickCount64() + ms;
    MSG m;
    while (GetTickCount64() < end) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(10);
    }
}

static void Shot(HWND h, const std::wstring& file) {
    RECT r;
    GetWindowRect(h, &r);
    int w = r.right - r.left, hh = r.bottom - r.top;
    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    HBITMAP bmp = CreateCompatibleBitmap(sdc, w, hh);
    HGDIOBJ old = SelectObject(mdc, bmp);
    PrintWindow(h, mdc, PW_RENDERFULLCONTENT);
    SelectObject(mdc, old);
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    ComPtr<IWICBitmap> wb;
    f->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &wb);
    ComPtr<IWICStream> st;
    f->CreateStream(&st);
    st->InitializeFromFilename(file.c_str(), GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> enc;
    f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(st.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> fr;
    enc->CreateNewFrame(&fr, nullptr);
    fr->Initialize(nullptr);
    fr->WriteSource(wb.Get(), nullptr);
    fr->Commit();
    enc->Commit();
    DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
}

int UiShot(const std::vector<std::wstring>& a) {
    std::wstring dir = a[2];
    CreateDirectoryW(dir.c_str(), nullptr);
    HWND main = CreateMainWindow();
    ShowWindow(main, SW_SHOWNA);
    Pump(300);
    Shot(main, JoinPath(dir, L"main_empty.png"));
    if (a.size() >= 5) {
        DebugAddAndStart({a[3]}, a[4]);
        while (DebugRunning()) Pump(100);
        DebugSelectFirst();
        Pump(300);
        Shot(main, JoinPath(dir, L"main_done.png"));
    }
    ShowAbout(main);
    Pump(300);
    Shot(FindWindowW(L"PicSaveCompAbout", nullptr), JoinPath(dir, L"about.png"));
    SendMessageW(FindWindowW(L"PicSaveCompAbout", nullptr), WM_CLOSE, 0, 0);
    ShowHelp(main);
    Pump(300);
    HWND help = FindWindowW(L"PicSaveCompHelp", nullptr);
    Shot(help, JoinPath(dir, L"help.png"));
    ShowWindow(help, SW_HIDE);
    if (a.size() >= 5) {
        // az első kép és a tömörített párja
        // EN: the first image and its compressed pair
        std::vector<Job> jobs = FindJpegs({a[3]}, true);
        if (!jobs.empty()) {
            std::wstring dst = JoinPath(a[4], jobs[0].rel);
            HWND c = CreateCompare(main, jobs[0].src, dst, false, L"", 0);
            Pump(1500);
            Shot(c, JoinPath(dir, L"compare.png"));
            // nagyítás görgővel a kurzor felé, majd húzás – a két képnek együtt kell mozdulnia
            // EN: zoom with the wheel towards the cursor, then drag – both images must move together
            HWND pane = FindWindowExW(c, nullptr, L"PicSaveCompView", nullptr);
            RECT pr;
            GetWindowRect(pane, &pr);
            for (int i = 0; i < 5; i++)
                SendMessageW(pane, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(pr.left + 260, pr.top + 230));
            SendMessageW(pane, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(300, 300));
            SendMessageW(pane, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(360, 340));
            SendMessageW(pane, WM_LBUTTONUP, 0, MAKELPARAM(360, 340));
            Pump(400);
            Shot(c, JoinPath(dir, L"compare_zoom.png"));
            CompareSetMode(c, 1);
            Pump(300);
            Shot(c, JoinPath(dir, L"compare_split.png"));
            CompareSetMode(c, 2);
            Pump(500);
            Shot(c, JoinPath(dir, L"compare_diff.png"));
        }
    }
    DestroyWindow(main);
    return 0;
}
#endif
