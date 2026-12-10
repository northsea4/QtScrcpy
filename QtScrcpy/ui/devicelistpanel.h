#ifndef DEVICELISTPANEL_H
#define DEVICELISTPANEL_H

#include <QList>
#include <QString>
#include <QWidget>

#include "devicelistdelegate.h"

class QEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QResizeEvent;
class QStackedWidget;
class QTimer;

struct DeviceEntry
{
    QString serial;
    QString nickName;
    DeviceConnType connType = DeviceConnType::Usb;
    bool mirroring = false;
    int fps = 0;
};

class DeviceListPanel : public QWidget
{
    Q_OBJECT

public:
    explicit DeviceListPanel(QWidget *parent = nullptr);

    void setDevices(const QList<DeviceEntry> &devices);
    void setDeviceMirrorState(const QString &serial, bool mirroring, int fps = 0);
    void setDeviceNickName(const QString &serial, const QString &nickName);

    QString selectedSerial() const;
    void selectSerial(const QString &serial);

    int totalDeviceCount() const;
    int mirroringDeviceCount() const;
    QList<DeviceEntry> devices() const;

    void refreshTheme();

signals:
    void currentDeviceChanged(const QString &serial);
    void deviceDoubleClicked(const QString &serial);
    void refreshRequested();
    void countsChanged(int total, int mirroring);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum FilterMode
    {
        FilterAll = 0,
        FilterMirroring,
        FilterUsb,
        FilterWireless
    };

    void setupUi();
    void applyFilterAndPopulate();
    void updateFilterBarVisibility();
    void scheduleFilterVisibilityCheck();
    void setActiveFilter(FilterMode mode);
    void updateChipStates();
    void emitCounts();
    bool hasActiveFilter() const;
    bool matchesFilter(const DeviceEntry &entry, const QString &query) const;
    void updateFooterItemText();

private:
    QList<DeviceEntry> m_devices;
    QString m_selectedSerial;
    FilterMode m_activeFilter;
    bool m_updatingList;

    QWidget *m_filterContainer;
    QFrame *m_searchBox;
    QLabel *m_searchIconLabel;
    QLineEdit *m_searchEdit;
    QPushButton *m_chipAll;
    QPushButton *m_chipMirroring;
    QPushButton *m_chipUsb;
    QPushButton *m_chipWireless;
    QLabel *m_filterCountLabel;

    QStackedWidget *m_stack;
    QLabel *m_emptyIconLabel;
    QPushButton *m_emptyRefreshBtn;
    QListWidget *m_listWidget;
    QLabel *m_noMatchIconLabel;
    QPushButton *m_resetFilterBtn;

    QTimer *m_filterDebounceTimer;
};

#endif // DEVICELISTPANEL_H
