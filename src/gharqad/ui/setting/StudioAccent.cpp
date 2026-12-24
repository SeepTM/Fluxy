#include <nekobox/ui/StudioAccent.hpp>
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstring>
#endif

QColor StudioAccent::systemAccent() {
#ifdef Q_OS_WIN
    // DwmGetColorizationColor is read-only. Resolve from the trusted system32
    // directory instead of searching the portable application directory.
    using ReadColor = HRESULT (WINAPI *)(DWORD*, BOOL*);
    struct Dwm {
        HMODULE dll = LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        ReadColor get = nullptr;
        Dwm() {
            if(!dll) return;
            FARPROC address=GetProcAddress(dll,"DwmGetColorizationColor");
            static_assert(sizeof(address)==sizeof(get));
            std::memcpy(&get,&address,sizeof(get));
        }
        ~Dwm() { if(dll) FreeLibrary(dll); }
    };
    static const Dwm dwm;
    DWORD color = 0;
    BOOL opaqueBlend = FALSE;
    if(dwm.get && SUCCEEDED(dwm.get(&color,&opaqueBlend))) {
        // DWM reports 0xAARRGGBB; paint opaque RGB so the OS alpha/blend
        // does not generate inconsistent button/background contrast.
        return QColor(int((color>>16)&255),int((color>>8)&255),int(color&255));
    }
#endif
    return defaultAccent();
}