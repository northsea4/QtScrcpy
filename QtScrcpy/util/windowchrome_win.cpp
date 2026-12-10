#include "windowchrome.h"

#include <cstring>

#include <QWidget>
#include <QWindow>
#include <QtGlobal>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace WindowChrome {

namespace {

typedef HRESULT(WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);

const DWORD kDwmwaUseImmersiveDarkMode = 20;
const DWORD kDwmwaUseImmersiveDarkModeBefore20H1 = 19;

DwmSetWindowAttributeFn resolveDwmSetWindowAttribute()
{
    static bool resolved = false;
    static DwmSetWindowAttributeFn fn = nullptr;
    if (!resolved) {
        resolved = true;
        HMODULE dwmapi = GetModuleHandleW(L"dwmapi.dll");
        if (!dwmapi) {
            dwmapi = LoadLibraryW(L"dwmapi.dll");
        }
        if (dwmapi) {
            FARPROC proc = GetProcAddress(dwmapi, "DwmSetWindowAttribute");
            if (proc) {
                static_assert(sizeof(fn) == sizeof(proc), "Function pointer size mismatch");
                std::memcpy(&fn, &proc, sizeof(fn));
            }
        }
    }
    return fn;
}

HWND resolveHwnd(QWidget *window)
{
    if (!window) {
        return nullptr;
    }

    QWidget *target = window->window();
    if (!target) {
        return nullptr;
    }

    const WId wid = target->winId();
    if (!wid) {
        return nullptr;
    }

    return reinterpret_cast<HWND>(wid);
}

} // namespace

void applyWindowChrome(QWidget *window, bool isDark, bool unifiedTitleBar)
{
    Q_UNUSED(unifiedTitleBar);
    updateTheme(window, isDark);
}

void updateTheme(QWidget *window, bool isDark)
{
    HWND hwnd = resolveHwnd(window);
    if (!hwnd) {
        return;
    }

    DwmSetWindowAttributeFn dwmSetWindowAttribute = resolveDwmSetWindowAttribute();
    if (!dwmSetWindowAttribute) {
        return;
    }

    const BOOL darkValue = isDark ? TRUE : FALSE;
    const bool ok = SUCCEEDED(dwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &darkValue, sizeof(darkValue)))
                    || SUCCEEDED(dwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeBefore20H1, &darkValue, sizeof(darkValue)));
    if (ok && IsWindowVisible(hwnd)) {
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

bool supportsUnifiedTitleBar()
{
    return false;
}

int leadingTrafficLightInset()
{
    return 0;
}

void startSystemMove(QWidget *window)
{
    if (!window) {
        return;
    }

    QWidget *target = window->window();
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    if (target) {
        if (QWindow *qWindow = target->windowHandle()) {
            qWindow->startSystemMove();
        }
    }
#else
    Q_UNUSED(target);
#endif
}

} // namespace WindowChrome
