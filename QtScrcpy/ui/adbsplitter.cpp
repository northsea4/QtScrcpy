#include "adbsplitter.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
#include <QEnterEvent>
#endif

#include "thememanager.h"

namespace {

const int kHandleThickness = 10;

} // namespace

AdbSplitterHandle::AdbSplitterHandle(Qt::Orientation orientation, QSplitter *parent)
    : QSplitterHandle(orientation, parent)
    , m_hovered(false)
{
    setMouseTracking(true);
    setCursor(orientation == Qt::Vertical ? Qt::SplitVCursor : Qt::SplitHCursor);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
            this, [this](ThemeMode) { update(); });
}

QSize AdbSplitterHandle::sizeHint() const
{
    if (orientation() == Qt::Vertical) {
        return QSize(QSplitterHandle::sizeHint().width(), kHandleThickness);
    }
    return QSize(kHandleThickness, QSplitterHandle::sizeHint().height());
}

void AdbSplitterHandle::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const ThemeTokens &t = ThemeManager::instance().tokens();
    const QColor pillColor = m_hovered ? t.primary : t.borderStrong;

    painter.setPen(Qt::NoPen);
    painter.setBrush(pillColor);

    if (orientation() == Qt::Vertical) {
        const qreal pillW = qMin(48.0, qMax(24.0, width() * 0.16));
        const qreal pillH = 4.0;
        const QRectF pillRect(
            (width() - pillW) / 2.0,
            (height() - pillH) / 2.0,
            pillW,
            pillH);
        painter.drawRoundedRect(pillRect, 2.0, 2.0);
    } else {
        const qreal pillW = 4.0;
        const qreal pillH = qMin(48.0, qMax(24.0, height() * 0.16));
        const QRectF pillRect(
            (width() - pillW) / 2.0,
            (height() - pillH) / 2.0,
            pillW,
            pillH);
        painter.drawRoundedRect(pillRect, 2.0, 2.0);
    }
}

void AdbSplitterHandle::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event && event->button() == Qt::LeftButton) {
        emit doubleClicked();
        event->accept();
        return;
    }
    QSplitterHandle::mouseDoubleClickEvent(event);
}

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
void AdbSplitterHandle::enterEvent(QEnterEvent *event)
#else
void AdbSplitterHandle::enterEvent(QEvent *event)
#endif
{
    m_hovered = true;
    update();
    QSplitterHandle::enterEvent(event);
}

void AdbSplitterHandle::leaveEvent(QEvent *event)
{
    m_hovered = false;
    update();
    QSplitterHandle::leaveEvent(event);
}

AdbSplitter::AdbSplitter(QWidget *parent)
    : QSplitter(Qt::Vertical, parent)
{
    initSplitter();
}

AdbSplitter::AdbSplitter(Qt::Orientation orientation, QWidget *parent)
    : QSplitter(orientation, parent)
{
    initSplitter();
}

void AdbSplitter::initSplitter()
{
    setHandleWidth(kHandleThickness);
    setChildrenCollapsible(false);
    setProperty("compactSplitter", true);
}

void AdbSplitter::setHandleToolTip(const QString &toolTip)
{
    m_handleToolTip = toolTip;
    for (int i = 0; i < count(); ++i) {
        if (QSplitterHandle *h = handle(i)) {
            h->setToolTip(m_handleToolTip);
        }
    }
}

QString AdbSplitter::handleToolTip() const
{
    return m_handleToolTip;
}

QSplitterHandle *AdbSplitter::createHandle()
{
    AdbSplitterHandle *handle = new AdbSplitterHandle(orientation(), this);
    if (!m_handleToolTip.isEmpty()) {
        handle->setToolTip(m_handleToolTip);
    }
    connect(handle, &AdbSplitterHandle::doubleClicked, this, &AdbSplitter::handleDoubleClicked);
    return handle;
}
