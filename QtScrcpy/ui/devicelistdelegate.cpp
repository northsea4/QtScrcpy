#include "devicelistdelegate.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include "thememanager.h"

namespace {

const int kCardRowHeight = 56;
const int kFooterRowHeight = 28;

} // namespace

DeviceListDelegate::DeviceListDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

int DeviceListDelegate::cardRowHeight()
{
    return kCardRowHeight;
}

int DeviceListDelegate::footerRowHeight()
{
    return kFooterRowHeight;
}

QSize DeviceListDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const int width = option.rect.width() > 0 ? option.rect.width() : 280;
    if (index.data(DeviceIsFooterRole).toBool()) {
        return QSize(width, kFooterRowHeight);
    }
    return QSize(width, kCardRowHeight);
}

void DeviceListDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const
{
    if (!painter || !index.isValid()) {
        return;
    }

    const ThemeTokens &t = ThemeManager::instance().tokens();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Footer hint row
    if (index.data(DeviceIsFooterRole).toBool()) {
        QFont footerFont = option.font;
        footerFont.setPixelSize(11);
        painter->setFont(footerFont);
        painter->setPen(t.textDim);
        const QString footerText = index.data(Qt::DisplayRole).toString();
        painter->drawText(option.rect.adjusted(8, 2, -8, -2), Qt::AlignCenter, footerText);
        painter->restore();
        return;
    }

    const QString serial = index.data(DeviceSerialRole).toString();
    const QString nickName = index.data(DeviceNickNameRole).toString().trimmed();
    const QString displayTitle = nickName.isEmpty() ? serial : nickName;
    const DeviceConnType connType = static_cast<DeviceConnType>(index.data(DeviceConnTypeRole).toInt());
    const bool mirroring = index.data(DeviceMirroringRole).toBool();
    const int fps = index.data(DeviceFpsRole).toInt();

    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);

    // Outer card rectangle
    const QRectF cardRect = QRectF(option.rect).adjusted(2.0, 3.0, -2.0, -3.0);
    QColor bgColor = t.surface2;
    QColor borderColor = t.border;
    if (selected) {
        bgColor = t.primarySoft;
        borderColor = t.primary;
    } else if (hovered) {
        bgColor = t.surface3;
        borderColor = t.borderStrong;
    }

    QPainterPath cardPath;
    cardPath.addRoundedRect(cardRect, 7.0, 7.0);
    painter->fillPath(cardPath, bgColor);
    painter->setPen(QPen(borderColor, 1.0));
    painter->drawPath(cardPath);

    // Status dot on the left
    const qreal dotCenterX = cardRect.left() + 15.0;
    const qreal dotCenterY = cardRect.center().y();
    if (mirroring) {
        QColor glowColor = t.success;
        glowColor.setAlpha(64);
        painter->setPen(Qt::NoPen);
        painter->setBrush(glowColor);
        painter->drawEllipse(QPointF(dotCenterX, dotCenterY), 6.5, 6.5);
    }
    painter->setPen(Qt::NoPen);
    painter->setBrush(mirroring ? t.success : t.textDim);
    painter->drawEllipse(QPointF(dotCenterX, dotCenterY), 3.6, 3.6);

    // Right-side status badge / standby label
    QFont statusFont = option.font;
    statusFont.setPixelSize(11);
    statusFont.setWeight(mirroring ? QFont::DemiBold : QFont::Normal);
    const QFontMetrics statusFm(statusFont);

    const QString statusText = mirroring
        ? (fps > 0 ? QStringLiteral("LIVE · %1fps").arg(fps) : QStringLiteral("LIVE"))
        : tr("Standby");

    const int statusPadH = mirroring ? 8 : 2;
    const int statusWidth = statusFm.horizontalAdvance(statusText) + statusPadH * 2;
    const int statusHeight = 20;
    const QRectF statusRect(
        cardRect.right() - 10.0 - statusWidth,
        cardRect.center().y() - statusHeight / 2.0,
        statusWidth,
        statusHeight);

    if (mirroring) {
        QPainterPath badgePath;
        badgePath.addRoundedRect(statusRect, 9.0, 9.0);
        painter->fillPath(badgePath, t.successSoft);
        painter->setPen(t.success);
    } else {
        painter->setPen(t.textDim);
    }
    painter->setFont(statusFont);
    painter->drawText(statusRect, Qt::AlignCenter, statusText);

    // Content column between dot and right status
    const qreal contentLeft = cardRect.left() + 28.0;
    const qreal contentRight = statusRect.left() - 8.0;
    const qreal contentWidth = qMax(40.0, contentRight - contentLeft);

    // Connection type badge
    QString connLabel;
    QColor connBg;
    QColor connFg;
    switch (connType) {
    case DeviceConnType::Mdns:
        connLabel = QStringLiteral("mDNS");
        connBg = t.warningSoft;
        connFg = t.warning;
        break;
    case DeviceConnType::Wifi:
        connLabel = QStringLiteral("Wi-Fi");
        connBg = t.successSoft;
        connFg = t.success;
        break;
    case DeviceConnType::Usb:
    default:
        connLabel = QStringLiteral("USB");
        connBg = t.primarySoft;
        connFg = t.primary;
        break;
    }

    QFont badgeFont = option.font;
    badgeFont.setPixelSize(10);
    badgeFont.setWeight(QFont::DemiBold);
    const QFontMetrics badgeFm(badgeFont);
    const int connBadgeW = badgeFm.horizontalAdvance(connLabel) + 10;
    const int connBadgeH = 16;

    // Row 1: bold nickname + connection badge
    QFont titleFont = option.font;
    titleFont.setPixelSize(12);
    titleFont.setWeight(QFont::DemiBold);
    const QFontMetrics titleFm(titleFont);

    const qreal row1Top = cardRect.top() + 7.0;
    const qreal row1Height = 18.0;
    const qreal maxTitleW = qMax(24.0, contentWidth - connBadgeW - 6.0);
    const QString elidedTitle = titleFm.elidedText(displayTitle, Qt::ElideRight, qRound(maxTitleW));
    const int actualTitleW = qMin(qRound(maxTitleW), titleFm.horizontalAdvance(elidedTitle));

    painter->setFont(titleFont);
    painter->setPen(t.text);
    painter->drawText(
        QRectF(contentLeft, row1Top, actualTitleW + 2.0, row1Height),
        Qt::AlignLeft | Qt::AlignVCenter,
        elidedTitle);

    const QRectF connRect(
        contentLeft + actualTitleW + 6.0,
        row1Top + (row1Height - connBadgeH) / 2.0,
        connBadgeW,
        connBadgeH);
    QPainterPath connPath;
    connPath.addRoundedRect(connRect, 4.0, 4.0);
    painter->fillPath(connPath, connBg);
    painter->setFont(badgeFont);
    painter->setPen(connFg);
    painter->drawText(connRect, Qt::AlignCenter, connLabel);

    // Row 2: hardware serial / IP:port
    QFont subFont = option.font;
    subFont.setPixelSize(11);
    const QFontMetrics subFm(subFont);
    const QString elidedSerial = subFm.elidedText(serial, Qt::ElideRight, qRound(contentWidth));

    painter->setFont(subFont);
    painter->setPen(t.textSub);
    painter->drawText(
        QRectF(contentLeft, cardRect.top() + 27.0, contentWidth, 16.0),
        Qt::AlignLeft | Qt::AlignVCenter,
        elidedSerial);

    painter->restore();
}
