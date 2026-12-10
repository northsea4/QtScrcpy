#ifndef DIALOG_H
#define DIALOG_H

#include <QWidget>
#include <QPointer>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QHash>
#include <QList>
#include <QListWidget>
#include <QSet>
#include <QStringList>
#include <QTimer>


#include "adbprocess.h"
#include "../QtScrcpyCore/include/QtScrcpyCore.h"
#include "audio/audiooutput.h"
#include "devicelistdelegate.h"
#include "presetconfigdialog.h"

namespace Ui
{
    class Widget;
}

class QYUVOpenGLWidget;
class QAction;
class QButtonGroup;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QCheckBox;
class QGroupBox;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QSpinBox;
class QTabWidget;
class QToolButton;
class AdbSplitter;
class DeviceListPanel;
class DeviceFpsObserver;
class Dialog : public QWidget
{
    Q_OBJECT

public:
    explicit Dialog(QWidget *parent = 0);
    ~Dialog();

    void outLog(const QString &log, bool newLine = true);
    bool filterLog(const QString &log);
    void getIPbyIp();
    // show the main window (e.g. when hidden in the tray) and give it focus
    void bringToFront();

private slots:
    void onDeviceConnected(bool success, const QString& serial, const QString& deviceName, const QSize& size);
    void onDeviceDisconnected(QString serial);

    void on_updateDevice_clicked();
    void on_startServerBtn_clicked();
    void on_stopServerBtn_clicked();
    void on_wirelessConnectBtn_clicked();
    void on_startAdbdBtn_clicked();
    void on_getIPBtn_clicked();
    void on_wirelessDisConnectBtn_clicked();
    void on_selectRecordPathBtn_clicked();
    void on_recordPathEdt_textChanged(const QString &arg1);
    void on_adbCommandBtn_clicked();
    void on_stopAdbBtn_clicked();
    void on_clearOut_clicked();
    void on_stopAllServerBtn_clicked();
    void on_refreshGameScriptBtn_clicked();
    void on_applyScriptBtn_clicked();
    void on_recordScreenCheck_clicked(bool checked);
    void on_usbConnectBtn_clicked();
    void on_wifiConnectBtn_clicked();
    void on_connectedPhoneList_itemDoubleClicked(QListWidgetItem *item);
    void on_updateNameBtn_clicked();
    void on_useSingleModeCheck_clicked();
    void on_serialBox_currentIndexChanged(const QString &arg1);

    void on_startAudioBtn_clicked();

    void on_stopAudioBtn_clicked();

    void on_installSndcpyBtn_clicked();

    void on_autoUpdatecheckBox_toggled(bool checked);

    void on_codecModeBox_currentIndexChanged(int index);
    void on_presetConfigBtn_clicked();

    void on_videoSourceBox_currentIndexChanged(int index);
    void on_refreshCameraBtn_clicked();

    void showIpEditMenu(const QPoint &pos);
    void onDevicePanelSelectionChanged(const QString &serial);
    void onDevicePanelDoubleClicked(const QString &serial);
    void onDeviceCountsChanged(int total, int mirroring);
    void onAdbSplitterDoubleClicked();
    void toggleAdbCollapsed();
    void toggleAdbMaximized();

private:
    bool checkAdbRun();
    void initUI();
    void updateBootConfig(bool toView = true);
    void execAdbCmd();
    void delayMs(int ms);
    QString getGameScript(const QString &fileName);
    void slotActivated(QSystemTrayIcon::ActivationReason reason);
    int findDeviceFromeSerialBox(bool wifi);
    quint32 getBitRate();
    const QString &getServerPath();
    void initAdvancedConfigUi(QWidget *parent);
    void loadAdvancedConfig();
    void saveAdvancedConfig();
    void openUserDirectory(const QString &path);
    void refreshApps();
    void updateVideoSourceUi();
    void updateRecordUiState();
    void initAdvancedDisplayUi();
    void updateAdvancedDisplayUi();
    void loadIpHistory();
    void saveIpHistory(const QString &ip);
    void loadPortHistory();
    void savePortHistory(const QString &port);
    void updateWirelessHistoryMenu();

    void showPortEditMenu(const QPoint &pos);
    void syncPresetLevelToUi();
    void discoverMdnsDevices();
    void connectNextMdnsEndpoint();
    void stopMdnsDiscovery();
    void scheduleDevicesRefreshAfterMdns();

    DeviceConnType classifyDeviceConnType(const QString &serial) const;
    static bool parseWirelessEndpoint(const QString &serial, QString &ip, QString &port);
    void updateDeviceControlsEnabled();
    void updateStatusBadges(int total, int mirroring);
    void updateTabTargetLabel();
    void updateDecodeModeHint();
    void updatePresetConfigBtnStyle();
    void updateAdbLogCountBadge();
    void applySelectedTheme(const QString &theme);
    void syncThemeButtons();
    void updateSimpleModeButton();
    void refreshThemeVisuals();
    void applyInitialAdbSplitSizes();
    int startConfigTopNaturalHeight() const;
    void onDeviceFpsUpdated(const QString &serial, int fps);
    void detachFpsObserver(const QString &serial);
    void detachAllFpsObservers();

    friend class DeviceFpsObserver;

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    Ui::Widget *ui;
    qsc::AdbProcess m_adb;
    qsc::AdbProcess m_mdnsAdb;
    QTimer m_mdnsTimeoutTimer;
    QSet<QString> m_adbKnownSerials;
    QStringList m_pendingMdnsEndpoints;
    QString m_currentMdnsEndpoint;
    QHash<QString, qint64> m_mdnsFailedEndpoints;
    QSet<QString> m_mdnsManualDisconnected;
    QSet<QString> m_mdnsEndpoints;
    QSet<QString> m_mirroringSerials;
    QHash<QString, int> m_mirroringFps;
    QHash<QString, DeviceFpsObserver *> m_fpsObservers;
    bool m_mdnsConnectedAny = false;
    bool m_skipNextMdnsDiscovery = false;
    bool m_pendingDevicesRefreshAfterMdns = false;
    bool m_adbCollapsed = false;
    bool m_adbMaximized = false;
    bool m_initialSplitApplied = false;
    bool m_audioRunning = false;
    int m_adbLogCount = 0;
    int m_lastFullWidth = 1040;
    QList<int> m_savedSplitterSizes;
    QSystemTrayIcon *m_hideIcon;
    QFrame *m_topTitleBar = nullptr;
    QLabel *m_topVersionBadge = nullptr;
    QFrame *m_topStatusPill = nullptr;
    QLabel *m_topStatusDot = nullptr;
    QLabel *m_topStatusBadge = nullptr;
    QPushButton *m_simpleModeBtn = nullptr;
    QLabel *m_deviceCountBadge = nullptr;
    QPushButton *m_autoRefreshPill = nullptr;
    QToolButton *m_deviceHeaderRefreshBtn = nullptr;
    DeviceListPanel *m_deviceListPanel = nullptr;
    QToolButton *m_clearHistoryBtn = nullptr;
    QMenu *m_clearHistoryMenu = nullptr;
    QAction *m_clearIpHistoryAction = nullptr;
    QAction *m_clearPortHistoryAction = nullptr;
    QAction *m_clearAllHistoryAction = nullptr;
    QFrame *m_segmentedBar = nullptr;
    QButtonGroup *m_tabButtonGroup = nullptr;
    QPushButton *m_tabButtons[3] = { nullptr, nullptr, nullptr };
    QLabel *m_tabTargetLabel = nullptr;
    QTabWidget *m_configTabs = nullptr;
    QLabel *m_decodeModeHintLabel = nullptr;
    AdbSplitter *m_adbSplitter = nullptr;
    QScrollArea *m_startConfigTopScroll = nullptr;
    QWidget *m_startConfigCardsWidget = nullptr;
    QFrame *m_adbCard = nullptr;
    QWidget *m_adbHeaderWidget = nullptr;
    QLabel *m_adbTitleIconLabel = nullptr;
    QLabel *m_adbLogCountBadge = nullptr;
    QToolButton *m_adbCollapseBtn = nullptr;
    QToolButton *m_adbMaximizeBtn = nullptr;
    QWidget *m_adbBodyWidget = nullptr;
    QFrame *m_advancedDisplayCard = nullptr;
    QCheckBox *m_advancedDisplayCheck = nullptr;
    QWidget *m_advancedDisplayBody = nullptr;
    QButtonGroup *m_themeButtonGroup = nullptr;
    QPushButton *m_themeDarkBtn = nullptr;
    QPushButton *m_themeLightBtn = nullptr;
    QPushButton *m_openConfigDirBtn = nullptr;
    QPushButton *m_openKeymapDirBtn = nullptr;
    QComboBox *m_configLanguageBox = nullptr;
    QLineEdit *m_configTitleEdit = nullptr;
    QLineEdit *m_configPushPathEdit = nullptr;
    QSpinBox *m_configMaxFpsSpin = nullptr;
    QCheckBox *m_configRenderExpiredCheck = nullptr;
    QCheckBox *m_configAutoDiscoverWirelessCheck = nullptr;
    QComboBox *m_configOpenGlBox = nullptr;
    QLineEdit *m_configServerPathEdit = nullptr;
    QLineEdit *m_configAdbPathEdit = nullptr;
    QLineEdit *m_configCodecOptionsEdit = nullptr;
    QLineEdit *m_configCodecNameEdit = nullptr;
    QComboBox *m_configLogLevelBox = nullptr;
    QComboBox *m_displayModeBox = nullptr;
    QLineEdit *m_displayIdEdit = nullptr;
    QLineEdit *m_newDisplayEdit = nullptr;
    QLineEdit *m_cropEdit = nullptr;
    QCheckBox *m_flexDisplayCheck = nullptr;
    QComboBox *m_displayImePolicyBox = nullptr;
    QCheckBox *m_vdSystemDecorationsCheck = nullptr;
    QCheckBox *m_vdDestroyContentCheck = nullptr;
    QCheckBox *m_keepActiveCheck = nullptr;
    QComboBox *m_startAppBox = nullptr;
    QPushButton *m_refreshAppsBtn = nullptr;
    QMenu *m_menu;
    QAction *m_showWindow;
    QAction *m_quit;
    AudioOutput m_audioOutput;
    QTimer m_autoUpdatetimer;
    quint32 m_prevBitRate = 2000000;
    int m_prevMaxSizeIndex = 0;
    QPointer<PresetConfigDialog> m_presetDialog;
};

#endif // DIALOG_H
