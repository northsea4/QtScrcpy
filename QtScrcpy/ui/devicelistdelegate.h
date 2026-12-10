#ifndef DEVICELISTDELEGATE_H
#define DEVICELISTDELEGATE_H

#include <QStyledItemDelegate>

enum class DeviceConnType
{
    Usb = 0,
    Mdns = 1,
    Wifi = 2
};

enum DeviceItemRole
{
    DeviceSerialRole = Qt::UserRole + 1,
    DeviceNickNameRole,
    DeviceConnTypeRole,
    DeviceMirroringRole,
    DeviceFpsRole,
    DeviceIsFooterRole
};

class DeviceListDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit DeviceListDelegate(QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    static int cardRowHeight();
    static int footerRowHeight();
};

#endif // DEVICELISTDELEGATE_H
