#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QSize>
#include <QString>

class QComboBox;
class QWidget;

enum class ThemeMode
{
    Dark,
    Light
};

struct ThemeTokens
{
    QColor bg;
    QColor titlebar;
    QColor surface;
    QColor surface2;
    QColor surface3;
    QColor input;
    QColor border;
    QColor borderStrong;
    QColor text;
    QColor textSub;
    QColor textDim;
    QColor primary;
    QColor primaryHover;
    QColor primarySoft;
    QColor success;
    QColor successSoft;
    QColor warning;
    QColor warningSoft;
    QColor danger;
    QColor dangerSoft;
};

class ThemeManager : public QObject
{
    Q_OBJECT

public:
    static ThemeManager &instance();

    ThemeMode currentTheme() const;
    bool isDark() const;
    QString themeName() const;
    const ThemeTokens &tokens() const;

    void applyTheme(ThemeMode mode);
    void applyTheme(const QString &themeName);

    QIcon icon(const QString &name, const QColor &color = QColor(), int size = 16) const;
    QPixmap pixmap(const QString &name, const QColor &color, const QSize &size) const;

    static void repolish(QWidget *w);
    static void polishComboBox(QComboBox *combo);

signals:
    void themeChanged(ThemeMode mode);

private:
    explicit ThemeManager(QObject *parent = nullptr);

    static ThemeTokens buildDarkTokens();
    static ThemeTokens buildLightTokens();
    static QPalette buildPalette(const ThemeTokens &t, bool dark);
    static QString resolveIconPath(const QString &name);

private:
    ThemeMode m_mode;
    ThemeTokens m_tokens;
};

#endif // THEMEMANAGER_H
