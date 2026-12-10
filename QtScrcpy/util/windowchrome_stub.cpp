#include "windowchrome.h"

#include <QtGlobal>

namespace WindowChrome {

void applyWindowChrome(QWidget *window, bool isDark, bool unifiedTitleBar)
{
    Q_UNUSED(window);
    Q_UNUSED(isDark);
    Q_UNUSED(unifiedTitleBar);
}

void updateTheme(QWidget *window, bool isDark)
{
    Q_UNUSED(window);
    Q_UNUSED(isDark);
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
    Q_UNUSED(window);
}

} // namespace WindowChrome
