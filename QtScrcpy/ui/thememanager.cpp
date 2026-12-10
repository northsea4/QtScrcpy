#include "thememanager.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QFile>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QWidget>

#include "windowchrome.h"

namespace {

class StyledComboBoxDelegate : public QStyledItemDelegate
{
public:
    explicit StyledComboBoxDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize sz = QStyledItemDelegate::sizeHint(option, index);
        sz.setHeight(qMax(30, sz.height()));
        return sz;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!painter || !index.isValid()) {
            return;
        }

        const ThemeTokens &t = ThemeManager::instance().tokens();
        const bool enabled = option.state.testFlag(QStyle::State_Enabled);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF bgRect = QRectF(option.rect).adjusted(2.0, 1.0, -2.0, -1.0);
        if (enabled && selected) {
            QPainterPath path;
            path.addRoundedRect(bgRect, 4.0, 4.0);
            painter->fillPath(path, hovered ? t.primaryHover : t.primary);
        } else if (enabled && hovered) {
            QPainterPath path;
            path.addRoundedRect(bgRect, 4.0, 4.0);
            painter->fillPath(path, t.surface3);
        }

        QColor textColor = t.text;
        if (!enabled) {
            textColor = t.textDim;
        } else if (selected) {
            textColor = QColor("#ffffff");
        }

        QRect textRect = option.rect.adjusted(10, 0, -10, 0);
        const QVariant iconVar = index.data(Qt::DecorationRole);
        if (iconVar.isValid() && iconVar.canConvert<QIcon>()) {
            const QIcon ic = qvariant_cast<QIcon>(iconVar);
            if (!ic.isNull()) {
                const int iconSize = 14;
                const QRect iconRect(
                    textRect.left(),
                    textRect.center().y() - iconSize / 2,
                    iconSize,
                    iconSize);
                ic.paint(painter, iconRect, Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
                textRect.setLeft(iconRect.right() + 6);
            }
        }

        painter->setFont(option.font);
        painter->setPen(textColor);
        const QFontMetrics fm(option.font);
        const QString text = fm.elidedText(
            index.data(Qt::DisplayRole).toString(),
            Qt::ElideRight,
            qMax(16, textRect.width()));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);

        painter->restore();
    }
};

} // namespace

ThemeManager &ThemeManager::instance()
{
    static ThemeManager mgr;
    return mgr;
}

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
    , m_mode(ThemeMode::Dark)
    , m_tokens(buildDarkTokens())
{
}

ThemeMode ThemeManager::currentTheme() const
{
    return m_mode;
}

bool ThemeManager::isDark() const
{
    return m_mode == ThemeMode::Dark;
}

QString ThemeManager::themeName() const
{
    return isDark() ? QStringLiteral("dark") : QStringLiteral("light");
}

const ThemeTokens &ThemeManager::tokens() const
{
    return m_tokens;
}

ThemeTokens ThemeManager::buildDarkTokens()
{
    ThemeTokens t;
    t.bg = QColor("#131519");
    t.titlebar = QColor("#171a20");
    t.surface = QColor("#1b1f26");
    t.surface2 = QColor("#222730");
    t.surface3 = QColor("#29303b");
    t.input = QColor("#14171c");
    t.border = QColor("#2b313d");
    t.borderStrong = QColor("#3a4252");
    t.text = QColor("#eef1f7");
    t.textSub = QColor("#a6b0c3");
    t.textDim = QColor("#6f7a8f");
    t.primary = QColor("#3b82f6");
    t.primaryHover = QColor("#2563eb");
    t.primarySoft = QColor(59, 130, 246, 41);
    t.success = QColor("#22c55e");
    t.successSoft = QColor(34, 197, 94, 38);
    t.warning = QColor("#f59e0b");
    t.warningSoft = QColor(245, 158, 11, 36);
    t.danger = QColor("#ef4444");
    t.dangerSoft = QColor(239, 68, 68, 36);
    return t;
}

ThemeTokens ThemeManager::buildLightTokens()
{
    ThemeTokens t;
    t.bg = QColor("#f1f4f8");
    t.titlebar = QColor("#e8ecf2");
    t.surface = QColor("#ffffff");
    t.surface2 = QColor("#f6f8fb");
    t.surface3 = QColor("#eaeff6");
    t.input = QColor("#ffffff");
    t.border = QColor("#dde3ec");
    t.borderStrong = QColor("#c5cfde");
    t.text = QColor("#151b26");
    t.textSub = QColor("#546075");
    t.textDim = QColor("#8a95a8");
    t.primary = QColor("#2563eb");
    t.primaryHover = QColor("#1d4ed8");
    t.primarySoft = QColor(37, 99, 235, 28);
    t.success = QColor("#16a34a");
    t.successSoft = QColor(22, 163, 74, 31);
    t.warning = QColor("#d97706");
    t.warningSoft = QColor(217, 119, 6, 31);
    t.danger = QColor("#dc2626");
    t.dangerSoft = QColor(220, 38, 38, 28);
    return t;
}

QPalette ThemeManager::buildPalette(const ThemeTokens &t, bool dark)
{
    QPalette p;
    p.setColor(QPalette::Window, t.bg);
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.input);
    p.setColor(QPalette::AlternateBase, t.surface2);
    p.setColor(QPalette::ToolTipBase, t.surface);
    p.setColor(QPalette::ToolTipText, t.text);
    p.setColor(QPalette::Text, t.text);
    p.setColor(QPalette::Button, t.surface2);
    p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::BrightText, QColor("#ffffff"));
    p.setColor(QPalette::Link, t.primary);
    p.setColor(QPalette::Highlight, t.primary);
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
#if (QT_VERSION >= QT_VERSION_CHECK(5, 12, 0))
    p.setColor(QPalette::PlaceholderText, t.textDim);
#endif

    const QColor disabledText = dark ? QColor("#586274") : QColor("#9ca6b8");
    const QColor disabledBase = dark ? QColor("#181b21") : QColor("#eef1f6");
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Base, disabledBase);
    p.setColor(QPalette::Disabled, QPalette::Button, disabledBase);
    return p;
}

void ThemeManager::applyTheme(ThemeMode mode)
{
    m_mode = mode;
    const bool dark = (mode == ThemeMode::Dark);
    m_tokens = dark ? buildDarkTokens() : buildLightTokens();

    if (qApp) {
        qApp->setPalette(buildPalette(m_tokens, dark));

        const QString qssPath = dark
            ? QStringLiteral(":/qss/dark.qss")
            : QStringLiteral(":/qss/light.qss");
        QFile file(qssPath);
        if (file.open(QFile::ReadOnly | QFile::Text)) {
            const QString qss = QString::fromUtf8(file.readAll());
            file.close();
            qApp->setStyleSheet(qss);
        } else {
            qWarning() << "Failed to load theme stylesheet:" << qssPath;
        }

        const QWidgetList topLevels = QApplication::topLevelWidgets();
        for (int i = 0; i < topLevels.size(); ++i) {
            QWidget *w = topLevels.at(i);
            if (w && w->isWindow() && w->testAttribute(Qt::WA_WState_Created)) {
                WindowChrome::updateTheme(w, dark);
            }
        }
    }

    emit themeChanged(m_mode);
}

void ThemeManager::applyTheme(const QString &themeName)
{
    if (themeName.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) {
        applyTheme(ThemeMode::Light);
    } else {
        applyTheme(ThemeMode::Dark);
    }
}

QString ThemeManager::resolveIconPath(const QString &name)
{
    if (name.startsWith(QStringLiteral(":/"))) {
        return name;
    }
    if (name.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
        return QStringLiteral(":/icons/") + name;
    }
    return QStringLiteral(":/icons/%1.svg").arg(name);
}

QPixmap ThemeManager::pixmap(const QString &name, const QColor &color, const QSize &size) const
{
    const QSize targetSize = size.isValid() && !size.isEmpty() ? size : QSize(16, 16);
    const QColor effectiveColor = color.isValid() ? color : m_tokens.text;

    QFile file(resolveIconPath(name));
    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "ThemeManager: SVG icon not found:" << name;
        return QPixmap();
    }

    QByteArray svgData = file.readAll();
    file.close();

    // Normalize currentColor so QtSvg renders crisp alpha mask for SourceIn tinting.
    svgData.replace("currentColor", "#000000");

    QSvgRenderer renderer(svgData);
    if (!renderer.isValid()) {
        qWarning() << "ThemeManager: invalid SVG icon:" << name;
        return QPixmap();
    }

    const qreal dpr = 2.0;
    const QSize pixelSize(
        qRound(targetSize.width() * dpr),
        qRound(targetSize.height() * dpr));

    QPixmap pm(pixelSize);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(QPointF(0.0, 0.0), QSizeF(targetSize)));

    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(QRectF(QPointF(0.0, 0.0), QSizeF(targetSize)), effectiveColor);
    painter.end();

    return pm;
}

QIcon ThemeManager::icon(const QString &name, const QColor &color, int size) const
{
    const QColor effectiveColor = color.isValid() ? color : m_tokens.text;
    const QSize iconSize(size > 0 ? size : 16, size > 0 ? size : 16);

    QIcon result;
    const QPixmap normalPm = pixmap(name, effectiveColor, iconSize);
    if (normalPm.isNull()) {
        return result;
    }

    QColor disabledColor = effectiveColor;
    disabledColor.setAlphaF(effectiveColor.alphaF() * 0.42);
    const QPixmap disabledPm = pixmap(name, disabledColor, iconSize);

    result.addPixmap(normalPm, QIcon::Normal, QIcon::Off);
    result.addPixmap(normalPm, QIcon::Active, QIcon::Off);
    result.addPixmap(normalPm, QIcon::Selected, QIcon::Off);
    if (!disabledPm.isNull()) {
        result.addPixmap(disabledPm, QIcon::Disabled, QIcon::Off);
    }
    return result;
}

void ThemeManager::repolish(QWidget *w)
{
    if (!w) {
        return;
    }
    if (QStyle *s = w->style()) {
        s->unpolish(w);
        s->polish(w);
    }
    w->update();
}

void ThemeManager::polishComboBox(QComboBox *combo)
{
    if (!combo) {
        return;
    }
    QAbstractItemView *view = combo->view();
    if (!view) {
        return;
    }
    view->setMouseTracking(true);
    if (QWidget *vp = view->viewport()) {
        vp->setMouseTracking(true);
        vp->setAttribute(Qt::WA_Hover, true);
    }
    if (!dynamic_cast<StyledComboBoxDelegate *>(view->itemDelegate())) {
        view->setItemDelegate(new StyledComboBoxDelegate(view));
    }
}
