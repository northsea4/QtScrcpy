#pragma once

class QWidget;

namespace WindowChrome {

void applyWindowChrome(QWidget *window, bool isDark, bool unifiedTitleBar);
void updateTheme(QWidget *window, bool isDark);
bool supportsUnifiedTitleBar();
int leadingTrafficLightInset();
void startSystemMove(QWidget *window);

} // namespace WindowChrome
