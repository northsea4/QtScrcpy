#include "windowchrome.h"

#include <QWidget>
#include <QWindow>
#include <QtGlobal>

#import <AppKit/AppKit.h>

namespace WindowChrome {

namespace {

NSWindow *resolveNSWindow(QWidget *window)
{
    if (!window) {
        return nil;
    }

    QWidget *target = window->window();
    if (!target) {
        return nil;
    }

    const WId wid = target->winId();
    if (!wid) {
        return nil;
    }

    NSView *view = (__bridge NSView *)(reinterpret_cast<void *>(wid));
    if (!view) {
        return nil;
    }

    return [view window];
}

} // namespace

void applyWindowChrome(QWidget *window, bool isDark, bool unifiedTitleBar)
{
    @autoreleasepool {
        NSWindow *nsWindow = resolveNSWindow(window);
        if (!nsWindow) {
            return;
        }

        const NSWindowStyleMask currentMask = [nsWindow styleMask];
        if (unifiedTitleBar) {
            if ((currentMask & NSWindowStyleMaskFullSizeContentView) == 0) {
                [nsWindow setStyleMask:(currentMask | NSWindowStyleMaskFullSizeContentView)];
            }
            [nsWindow setTitlebarAppearsTransparent:YES];
            [nsWindow setTitleVisibility:NSWindowTitleHidden];
            [nsWindow setMovableByWindowBackground:NO];
            if (@available(macOS 11.0, *)) {
                [nsWindow setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleNone];
            }
        } else {
            if ((currentMask & NSWindowStyleMaskFullSizeContentView) != 0) {
                [nsWindow setStyleMask:(currentMask & ~NSWindowStyleMaskFullSizeContentView)];
            }
            [nsWindow setTitlebarAppearsTransparent:NO];
            [nsWindow setTitleVisibility:NSWindowTitleVisible];
            if (@available(macOS 11.0, *)) {
                [nsWindow setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleAutomatic];
            }
        }

        updateTheme(window, isDark);
    }
}

void updateTheme(QWidget *window, bool isDark)
{
    @autoreleasepool {
        NSWindow *nsWindow = resolveNSWindow(window);
        if (!nsWindow) {
            return;
        }

        if (@available(macOS 10.14, *)) {
            NSAppearanceName appearanceName = isDark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
            NSAppearance *appearance = [NSAppearance appearanceNamed:appearanceName];
            if (appearance && [nsWindow appearance] != appearance) {
                [nsWindow setAppearance:appearance];
            }
        } else {
            Q_UNUSED(isDark);
        }
    }
}

bool supportsUnifiedTitleBar()
{
    return true;
}

int leadingTrafficLightInset()
{
    return 72;
}

void startSystemMove(QWidget *window)
{
    if (!window) {
        return;
    }

    QWidget *target = window->window();
    if (!target) {
        return;
    }

#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    if (QWindow *qWindow = target->windowHandle()) {
        if (qWindow->startSystemMove()) {
            return;
        }
    }
#endif

    @autoreleasepool {
        NSWindow *nsWindow = resolveNSWindow(target);
        if (!nsWindow) {
            return;
        }

        NSEvent *currentEvent = [NSApp currentEvent];
        if (!currentEvent) {
            return;
        }

        const NSEventType eventType = [currentEvent type];
        if (eventType == NSEventTypeLeftMouseDown || eventType == NSEventTypeLeftMouseDragged) {
            [nsWindow performWindowDragWithEvent:currentEvent];
        }
    }
}

} // namespace WindowChrome
