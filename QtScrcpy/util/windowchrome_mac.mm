#include "windowchrome.h"

#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QWidget>
#include <QWindow>
#include <QtGlobal>

#import <AppKit/AppKit.h>

namespace WindowChrome {

namespace {

const char kChromeGuardObjectName[] = "__qc_mac_window_chrome_guard";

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

void applyNativeAppearance(NSWindow *nsWindow, bool isDark)
{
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

void applyNativeChrome(NSWindow *nsWindow, bool isDark, bool unifiedTitleBar)
{
    if (!nsWindow) {
        return;
    }

    const NSWindowStyleMask currentMask = [nsWindow styleMask];
    if (unifiedTitleBar) {
        if ((currentMask & NSWindowStyleMaskFullSizeContentView) == 0) {
            [nsWindow setStyleMask:(currentMask | NSWindowStyleMaskFullSizeContentView)];
        }
        if (![nsWindow titlebarAppearsTransparent]) {
            [nsWindow setTitlebarAppearsTransparent:YES];
        }
        if ([nsWindow titleVisibility] != NSWindowTitleHidden) {
            [nsWindow setTitleVisibility:NSWindowTitleHidden];
        }
        if ([nsWindow isMovableByWindowBackground]) {
            [nsWindow setMovableByWindowBackground:NO];
        }
        if (@available(macOS 11.0, *)) {
            if ([nsWindow titlebarSeparatorStyle] != NSTitlebarSeparatorStyleNone) {
                [nsWindow setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleNone];
            }
        }
    } else {
        if ((currentMask & NSWindowStyleMaskFullSizeContentView) != 0) {
            [nsWindow setStyleMask:(currentMask & ~NSWindowStyleMaskFullSizeContentView)];
        }
        if ([nsWindow titlebarAppearsTransparent]) {
            [nsWindow setTitlebarAppearsTransparent:NO];
        }
        if ([nsWindow titleVisibility] != NSWindowTitleVisible) {
            [nsWindow setTitleVisibility:NSWindowTitleVisible];
        }
        if (@available(macOS 11.0, *)) {
            if ([nsWindow titlebarSeparatorStyle] != NSTitlebarSeparatorStyleAutomatic) {
                [nsWindow setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleAutomatic];
            }
        }
    }

    applyNativeAppearance(nsWindow, isDark);
}

// Qt5 Cocoa's QCocoaWindow::propagateSizeHints() recomputes NSWindow.styleMask
// from Qt::WindowFlags on resize / min-max size changes, stripping
// NSWindowStyleMaskFullSizeContentView. This guard restores unified chrome in O(1)
// whenever those native flags are dropped.
class MacWindowChromeGuard final : public QObject
{
public:
    explicit MacWindowChromeGuard(QWidget *target)
        : QObject(target)
        , m_widget(target)
        , m_isDark(true)
        , m_unifiedTitleBar(false)
        , m_applying(false)
    {
        setObjectName(QString::fromLatin1(kChromeGuardObjectName));
        if (m_widget) {
            m_widget->installEventFilter(this);
            attachToWindowHandle();
        }
    }

    void setConfig(bool isDark, bool unifiedTitleBar)
    {
        m_isDark = isDark;
        m_unifiedTitleBar = unifiedTitleBar;
        attachToWindowHandle();
    }

    void setDark(bool isDark)
    {
        m_isDark = isDark;
    }

    void ensureApplied()
    {
        if (m_applying || !m_widget) {
            return;
        }
        @autoreleasepool {
            NSWindow *nsWindow = resolveNSWindow(m_widget);
            if (!nsWindow) {
                return;
            }

            if (!needsRestore(nsWindow)) {
                return;
            }

            m_applying = true;
            applyNativeChrome(nsWindow, m_isDark, m_unifiedTitleBar);
            m_applying = false;
        }
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (!event || !m_widget) {
            return false;
        }

        const QEvent::Type type = event->type();
        if (watched == m_widget) {
            switch (type) {
            case QEvent::WinIdChange:
            case QEvent::Show:
                attachToWindowHandle();
                ensureApplied();
                break;
            case QEvent::Resize:
            case QEvent::LayoutRequest:
            case QEvent::WindowStateChange:
            case QEvent::Polish:
                ensureApplied();
                break;
            default:
                break;
            }
        } else if (watched == m_windowHandle) {
            switch (type) {
            case QEvent::Resize:
            case QEvent::Expose:
            case QEvent::UpdateRequest:
                ensureApplied();
                break;
            default:
                break;
            }
        }

        return false;
    }

private:
    void attachToWindowHandle()
    {
        if (!m_widget) {
            return;
        }
        QWindow *handle = m_widget->windowHandle();
        if (handle == m_windowHandle) {
            return;
        }
        if (m_windowHandle) {
            m_windowHandle->removeEventFilter(this);
        }
        m_windowHandle = handle;
        if (m_windowHandle) {
            m_windowHandle->installEventFilter(this);
        }
    }

    bool needsRestore(NSWindow *nsWindow) const
    {
        const NSWindowStyleMask mask = [nsWindow styleMask];
        const bool hasFullSize = (mask & NSWindowStyleMaskFullSizeContentView) != 0;
        if (m_unifiedTitleBar) {
            if (!hasFullSize
                || ![nsWindow titlebarAppearsTransparent]
                || [nsWindow titleVisibility] != NSWindowTitleHidden
                || [nsWindow isMovableByWindowBackground]) {
                return true;
            }
            if (@available(macOS 11.0, *)) {
                if ([nsWindow titlebarSeparatorStyle] != NSTitlebarSeparatorStyleNone) {
                    return true;
                }
            }
        } else {
            if (hasFullSize
                || [nsWindow titlebarAppearsTransparent]
                || [nsWindow titleVisibility] != NSWindowTitleVisible) {
                return true;
            }
        }

        if (@available(macOS 10.14, *)) {
            NSAppearanceName expectedName = m_isDark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
            NSAppearance *expected = [NSAppearance appearanceNamed:expectedName];
            if (expected && [nsWindow appearance] != expected) {
                return true;
            }
        }
        return false;
    }

private:
    QPointer<QWidget> m_widget;
    QPointer<QWindow> m_windowHandle;
    bool m_isDark;
    bool m_unifiedTitleBar;
    bool m_applying;
};

MacWindowChromeGuard *findOrCreateGuard(QWidget *target)
{
    if (!target) {
        return nullptr;
    }
    QObject *existing = target->findChild<QObject *>(
        QString::fromLatin1(kChromeGuardObjectName), Qt::FindDirectChildrenOnly);
    if (existing) {
        return static_cast<MacWindowChromeGuard *>(existing);
    }
    return new MacWindowChromeGuard(target);
}

MacWindowChromeGuard *findExistingGuard(QWidget *target)
{
    if (!target) {
        return nullptr;
    }
    QObject *existing = target->findChild<QObject *>(
        QString::fromLatin1(kChromeGuardObjectName), Qt::FindDirectChildrenOnly);
    return existing ? static_cast<MacWindowChromeGuard *>(existing) : nullptr;
}

} // namespace

void applyWindowChrome(QWidget *window, bool isDark, bool unifiedTitleBar)
{
    if (!window) {
        return;
    }

    QWidget *target = window->window();
    if (!target) {
        return;
    }

    MacWindowChromeGuard *guard = findOrCreateGuard(target);
    if (guard) {
        guard->setConfig(isDark, unifiedTitleBar);
        guard->ensureApplied();
        return;
    }

    @autoreleasepool {
        NSWindow *nsWindow = resolveNSWindow(target);
        if (!nsWindow) {
            return;
        }
        applyNativeChrome(nsWindow, isDark, unifiedTitleBar);
    }
}

void updateTheme(QWidget *window, bool isDark)
{
    if (!window) {
        return;
    }

    QWidget *target = window->window();
    if (!target) {
        return;
    }

    if (MacWindowChromeGuard *guard = findExistingGuard(target)) {
        guard->setDark(isDark);
    }

    @autoreleasepool {
        NSWindow *nsWindow = resolveNSWindow(target);
        if (!nsWindow) {
            return;
        }
        applyNativeAppearance(nsWindow, isDark);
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
