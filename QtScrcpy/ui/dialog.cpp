#include <QDebug>
#include <QAbstractButton>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFrame>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QShowEvent>
#include <QSizePolicy>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QStandardPaths>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QUrl>

#include "adbsplitter.h"
#include "config.h"
#include "devicelistpanel.h"
#include "dialog.h"
#include "styledmessagebox.h"
#include "thememanager.h"
#include "ui_dialog.h"
#include "videoform.h"
#include "../groupcontroller/groupcontroller.h"
#include "../util/windowchrome.h"

QString s_keyMapPath = "";
QString s_defaultKeyMapPath = "";

namespace {
class TopTitleBar final : public QFrame
{
public:
    explicit TopTitleBar(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event && event->button() == Qt::LeftButton && WindowChrome::supportsUnifiedTitleBar()) {
            QWidget *hit = childAt(event->pos());
            bool onInteractiveChild = false;
            while (hit && hit != this) {
                if (qobject_cast<QAbstractButton *>(hit)) {
                    onInteractiveChild = true;
                    break;
                }
                hit = hit->parentWidget();
            }
            if (!onInteractiveChild) {
                WindowChrome::startSystemMove(this);
                event->accept();
                return;
            }
        }
        QFrame::mousePressEvent(event);
    }
};

QFrame *makeHorizontalDivider(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setProperty("divider", true);
    line->setFixedHeight(1);
    line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return line;
}

QLabel *makeFieldLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("textTone", "sub");
    return label;
}
} // namespace

class DeviceFpsObserver final : public qsc::DeviceObserver
{
public:
    DeviceFpsObserver(Dialog *dialog, const QString &serial)
        : m_dialog(dialog)
        , m_serial(serial)
    {
    }

    void updateFPS(quint32 fps) override
    {
        if (m_dialog) {
            m_dialog->onDeviceFpsUpdated(m_serial, static_cast<int>(fps));
        }
    }

private:
    QPointer<Dialog> m_dialog;
    QString m_serial;
};

const QString &getKeyMapPath()
{
    if (s_keyMapPath.isEmpty()) {
        s_keyMapPath = QString::fromLocal8Bit(qgetenv("QTSCRCPY_KEYMAP_PATH"));
        if (s_keyMapPath.isEmpty()) {
            s_keyMapPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/keymap";
        }
        if (!QDir().mkpath(s_keyMapPath)) {
            qWarning() << "Failed to create keymap directory:" << s_keyMapPath;
        }
    }
    return s_keyMapPath;
}

const QString &getDefaultKeyMapPath()
{
    if (s_defaultKeyMapPath.isEmpty()) {
        s_defaultKeyMapPath = QString::fromLocal8Bit(qgetenv("QTSCRCPY_DEFAULT_KEYMAP_PATH"));
        if (s_defaultKeyMapPath.isEmpty()) {
            s_defaultKeyMapPath = QCoreApplication::applicationDirPath() + "/keymap";
        }
    }
    return s_defaultKeyMapPath;
}

void initializeKeyMapDirectory()
{
    const QDir defaultDir(getDefaultKeyMapPath());
    const QDir userDir(getKeyMapPath());
    if (!defaultDir.exists() || !userDir.exists()) {
        return;
    }

    const QFileInfoList defaults = defaultDir.entryInfoList(QStringList() << "*.json", QDir::Files);
    for (const QFileInfo &fileInfo : defaults) {
        const QString userFile = userDir.filePath(fileInfo.fileName());
        if (!QFileInfo::exists(userFile) && !QFile::copy(fileInfo.filePath(), userFile)) {
            qWarning() << "Failed to copy default keymap to:" << userFile;
        }
    }
}

Dialog::Dialog(QWidget *parent) : QWidget(parent), ui(new Ui::Widget)
{
    ui->setupUi(this);
    initializeKeyMapDirectory();
    initUI();

    updateBootConfig(true);
    updateRecordUiState();
    updateDeviceControlsEnabled();
    refreshThemeVisuals();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
            this, [this](ThemeMode) { refreshThemeVisuals(); });

    // Intel Mac 上如果配置文件遗留 decodeMode=1，强制重置为 0
    // （VideoToolbox 选项在 initUI() 中已被移除）
#if defined(Q_OS_MACOS) && !defined(__arm64__)
    if (ui->decodeModeBox->currentIndex() != 0) {
        ui->decodeModeBox->setCurrentIndex(0);
    }
#endif

    on_useSingleModeCheck_clicked();
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect availableGeometry = screen->availableGeometry();
        move(availableGeometry.x() + (availableGeometry.width() - width()) / 2,
             availableGeometry.y() + (availableGeometry.height() - height()) / 2);
    }
    on_updateDevice_clicked();

    connect(&m_autoUpdatetimer, &QTimer::timeout, this, &Dialog::on_updateDevice_clicked);
    if (ui->autoUpdatecheckBox->isChecked()) {
        m_autoUpdatetimer.start(5000);
    }

    connect(&m_adb, &qsc::AdbProcess::adbProcessResult, this, [this](qsc::AdbProcess::ADB_EXEC_RESULT processResult) {
        QString log = "";
        bool newLine = true;
        QStringList args = m_adb.arguments();

        switch (processResult) {
        case qsc::AdbProcess::AER_ERROR_START:
            break;
        case qsc::AdbProcess::AER_SUCCESS_START:
            log = "adb run";
            newLine = false;
            break;
        case qsc::AdbProcess::AER_ERROR_EXEC:
            //log = m_adb.getErrorOut();
            if (args.contains("devices")) {
                m_skipNextMdnsDiscovery = false;
            }
            if (args.contains("ifconfig") && args.contains("wlan0")) {
                getIPbyIp();
            }
            break;
        case qsc::AdbProcess::AER_ERROR_MISSING_BINARY:
            m_skipNextMdnsDiscovery = false;
            m_pendingDevicesRefreshAfterMdns = false;
            log = "adb not found";
            break;
        case qsc::AdbProcess::AER_SUCCESS_EXEC:
            //log = m_adb.getStdOut();
            if (args.contains("devices")) {
                const QStringList devices = m_adb.getDevicesSerialFromStdOut();
                const QString prevSerial = ui->serialBox->currentText().trimmed();

                ui->serialBox->blockSignals(true);
                ui->serialBox->clear();
                ui->connectedPhoneList->clear();
                m_adbKnownSerials.clear();

                QList<DeviceEntry> entries;
                entries.reserve(devices.size());
                for (const QString &item : devices) {
                    m_adbKnownSerials.insert(item);
                    ui->serialBox->addItem(item);

                    DeviceEntry entry;
                    entry.serial = item;
                    entry.nickName = Config::getInstance().getNickName(item);
                    entry.connType = classifyDeviceConnType(item);
                    entry.mirroring = m_mirroringSerials.contains(item);
                    entry.fps = m_mirroringFps.value(item, 0);
                    entries.append(entry);
                }

                if (!prevSerial.isEmpty()) {
                    const int idx = ui->serialBox->findText(prevSerial);
                    if (idx >= 0) {
                        ui->serialBox->setCurrentIndex(idx);
                    }
                }
                ui->serialBox->blockSignals(false);

                if (m_deviceListPanel) {
                    m_deviceListPanel->setDevices(entries);
                    const QString activeSerial = m_deviceListPanel->selectedSerial();
                    if (!activeSerial.isEmpty()) {
                        const int idx = ui->serialBox->findText(activeSerial);
                        if (idx >= 0 && ui->serialBox->currentIndex() != idx) {
                            ui->serialBox->blockSignals(true);
                            ui->serialBox->setCurrentIndex(idx);
                            ui->serialBox->blockSignals(false);
                        }
                        ui->userNameEdt->setText(Config::getInstance().getNickName(activeSerial));
                    } else {
                        ui->userNameEdt->clear();
                    }
                }
                updateDeviceControlsEnabled();

                static const QRegularExpression deviceLineRe(QStringLiteral("([^\\r\\n\\t]+)\\t(\\S+)"));
                const QString headerPrefix = QStringLiteral("List of devices attached");
                QRegularExpressionMatchIterator devIt = deviceLineRe.globalMatch(m_adb.getStdOut());
                while (devIt.hasNext()) {
                    QString listedSerial = devIt.next().captured(1).trimmed();
                    if (listedSerial.startsWith(headerPrefix)) {
                        listedSerial = listedSerial.mid(headerPrefix.size()).trimmed();
                    }
                    if (!listedSerial.isEmpty()) {
                        m_adbKnownSerials.insert(listedSerial);
                    }
                }
                if (m_skipNextMdnsDiscovery) {
                    m_skipNextMdnsDiscovery = false;
                } else {
                    discoverMdnsDevices();
                }
            } else if (args.contains("show") && args.contains("wlan0")) {
                QString ip = m_adb.getDeviceIPFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            } else if (args.contains("ifconfig") && args.contains("wlan0")) {
                QString ip = m_adb.getDeviceIPFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            } else if (args.contains("ip -o a")) {
                QString ip = m_adb.getDeviceIPByIpFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            }
            break;
        }
        if (!log.isEmpty()) {
            outLog(log, newLine);
        }
        if ((processResult == qsc::AdbProcess::AER_SUCCESS_EXEC
             || processResult == qsc::AdbProcess::AER_ERROR_EXEC)
            && m_pendingDevicesRefreshAfterMdns) {
            m_pendingDevicesRefreshAfterMdns = false;
            scheduleDevicesRefreshAfterMdns();
        }
    });

    m_mdnsTimeoutTimer.setSingleShot(true);
    connect(&m_mdnsTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_mdnsAdb.isRuning()) {
            qWarning() << "mdns adb command timed out:" << m_mdnsAdb.arguments() << m_currentMdnsEndpoint;
            m_mdnsAdb.kill();
        }
    });

    connect(&m_mdnsAdb, &qsc::AdbProcess::adbProcessResult, this, [this](qsc::AdbProcess::ADB_EXEC_RESULT processResult) {
        if (processResult == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            stopMdnsDiscovery();
            return;
        }
        if (processResult != qsc::AdbProcess::AER_SUCCESS_EXEC
            && processResult != qsc::AdbProcess::AER_ERROR_EXEC) {
            return;
        }
        m_mdnsTimeoutTimer.stop();

        const QStringList args = m_mdnsAdb.arguments();
        if (args.size() >= 2 && args[0] == "mdns" && args[1] == "services") {
            if (processResult != qsc::AdbProcess::AER_SUCCESS_EXEC
                || !Config::getInstance().getAutoDiscoverWireless()) {
                return;
            }

            static const QRegularExpression mdnsRe(
                QStringLiteral("(?:([A-Za-z0-9._-]+)[ \\t]+)?_adb-tls-connect\\._tcp\\.?[ \\t]+((?:\\d{1,3}\\.){3}\\d{1,3}:\\d{1,5}|\\[[0-9a-fA-F:]+\\]:\\d{1,5})"));
            auto isValidMdnsEndpoint = [](const QString &endpoint) -> bool {
                if (endpoint.isEmpty()
                    || endpoint.startsWith(QStringLiteral("127."))
                    || endpoint.startsWith(QStringLiteral("0.0.0.0:"))
                    || endpoint.startsWith(QStringLiteral("[::1]:"), Qt::CaseInsensitive)
                    || endpoint.startsWith(QStringLiteral("[::]:"), Qt::CaseInsensitive)) {
                    return false;
                }
                const auto colonIdx = endpoint.lastIndexOf(QLatin1Char(':'));
                if (colonIdx <= 0) {
                    return false;
                }
                bool portOk = false;
                const uint port = endpoint.mid(colonIdx + 1).toUInt(&portOk);
                return portOk && port >= 1u && port <= 65535u;
            };

            QHash<QString, QString> discoveredNow;
            QRegularExpressionMatchIterator it = mdnsRe.globalMatch(m_mdnsAdb.getStdOut());
            while (it.hasNext()) {
                const QRegularExpressionMatch match = it.next();
                QString instanceName = match.captured(1).trimmed();
                const int adbIdx = instanceName.indexOf(QStringLiteral("adb-"));
                if (adbIdx > 0) {
                    instanceName = instanceName.mid(adbIdx);
                }
                const QString endpoint = match.captured(2).trimmed();
                if (isValidMdnsEndpoint(endpoint)) {
                    discoveredNow.insert(endpoint, instanceName);
                    m_mdnsEndpoints.insert(endpoint);
                }
            }

            auto matchesSerialSet = [](const QString &endpoint, const QString &instanceName, const QSet<QString> &serialSet) {
                if (serialSet.contains(endpoint)) {
                    return true;
                }
                if (!instanceName.isEmpty()) {
                    const QString mdnsSerial = instanceName + QStringLiteral("._adb-tls-connect._tcp");
                    if (serialSet.contains(mdnsSerial) || serialSet.contains(mdnsSerial + QStringLiteral("."))) {
                        return true;
                    }
                }
                return false;
            };

            for (auto manualIt = m_mdnsManualDisconnected.begin(); manualIt != m_mdnsManualDisconnected.end();) {
                bool stillDiscovered = false;
                for (auto discIt = discoveredNow.cbegin(); discIt != discoveredNow.cend(); ++discIt) {
                    const QString &endpoint = discIt.key();
                    const QString &instanceName = discIt.value();
                    if (*manualIt == endpoint) {
                        stillDiscovered = true;
                        break;
                    }
                    if (!instanceName.isEmpty()) {
                        const QString mdnsSerial = instanceName + QStringLiteral("._adb-tls-connect._tcp");
                        if (*manualIt == mdnsSerial || *manualIt == mdnsSerial + QStringLiteral(".")) {
                            stillDiscovered = true;
                            break;
                        }
                    }
                }
                if (!stillDiscovered) {
                    manualIt = m_mdnsManualDisconnected.erase(manualIt);
                } else {
                    ++manualIt;
                }
            }

            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            const qint64 retryCooldownMs = 60000;
            for (auto failIt = m_mdnsFailedEndpoints.begin(); failIt != m_mdnsFailedEndpoints.end();) {
                if ((nowMs - failIt.value()) >= retryCooldownMs) {
                    failIt = m_mdnsFailedEndpoints.erase(failIt);
                } else {
                    ++failIt;
                }
            }
            for (auto discIt = discoveredNow.cbegin(); discIt != discoveredNow.cend(); ++discIt) {
                const QString &endpoint = discIt.key();
                const QString &instanceName = discIt.value();
                if (matchesSerialSet(endpoint, instanceName, m_adbKnownSerials)
                    || matchesSerialSet(endpoint, instanceName, m_mdnsManualDisconnected)
                    || m_mdnsFailedEndpoints.contains(endpoint)) {
                    continue;
                }
                if (!m_pendingMdnsEndpoints.contains(endpoint)) {
                    m_pendingMdnsEndpoints.append(endpoint);
                }
            }

            if (!m_pendingMdnsEndpoints.isEmpty()) {
                m_mdnsConnectedAny = false;
                connectNextMdnsEndpoint();
            }
            return;
        }

        if (args.size() >= 2 && args[0] == "connect") {
            const QString endpoint = m_currentMdnsEndpoint;
            m_currentMdnsEndpoint.clear();

            const QString output = (m_mdnsAdb.getStdOut() + QStringLiteral(" ") + m_mdnsAdb.getErrorOut()).trimmed();
            const bool alreadyConnected = (processResult == qsc::AdbProcess::AER_SUCCESS_EXEC)
                && output.contains(QStringLiteral("already connected to"), Qt::CaseInsensitive);
            const bool connected = (processResult == qsc::AdbProcess::AER_SUCCESS_EXEC)
                && !alreadyConnected
                && output.contains(QStringLiteral("connected to"), Qt::CaseInsensitive)
                && !output.contains(QStringLiteral("failed"), Qt::CaseInsensitive)
                && !output.contains(QStringLiteral("cannot"), Qt::CaseInsensitive)
                && !output.contains(QStringLiteral("unable"), Qt::CaseInsensitive);

            if (!endpoint.isEmpty()) {
                if (connected || alreadyConnected) {
                    m_mdnsEndpoints.insert(endpoint);
                }
                if (connected) {
                    m_mdnsFailedEndpoints.remove(endpoint);
                    m_mdnsConnectedAny = true;
                    outLog(QStringLiteral("mdns auto-connected: %1").arg(endpoint));
                } else {
                    m_mdnsFailedEndpoints.insert(endpoint, QDateTime::currentMSecsSinceEpoch());
                    qDebug() << "mdns auto-connect skipped/failed:" << endpoint << output;
                }
            }

            if (!m_pendingMdnsEndpoints.isEmpty()) {
                connectNextMdnsEndpoint();
            } else if (m_mdnsConnectedAny) {
                m_mdnsConnectedAny = false;
                scheduleDevicesRefreshAfterMdns();
            }
        }
    });

    m_hideIcon = new QSystemTrayIcon(this);
    m_hideIcon->setIcon(QIcon(":/image/tray/logo.png"));
    m_menu = new QMenu(this);
    m_quit = new QAction(this);
    m_showWindow = new QAction(this);
    m_showWindow->setText(tr("show"));
    m_quit->setText(tr("quit"));
    m_menu->addAction(m_showWindow);
    m_menu->addAction(m_quit);
    m_hideIcon->setContextMenu(m_menu);
    m_hideIcon->show();
    connect(m_showWindow, &QAction::triggered, this, &Dialog::show);
    connect(m_quit, &QAction::triggered, this, [this]() {
        m_hideIcon->hide();
        qApp->quit();
    });
    connect(m_hideIcon, &QSystemTrayIcon::activated, this, &Dialog::slotActivated);

    connect(&qsc::IDeviceManage::getInstance(), &qsc::IDeviceManage::deviceConnected, this, &Dialog::onDeviceConnected);
    connect(&qsc::IDeviceManage::getInstance(), &qsc::IDeviceManage::deviceDisconnected, this, &Dialog::onDeviceDisconnected);
}

Dialog::~Dialog()
{
    qDebug() << "~Dialog()";
    m_mdnsAdb.disconnect(this);
    stopMdnsDiscovery();
    detachAllFpsObservers();
    updateBootConfig(false);
    qsc::IDeviceManage::getInstance().disconnectAllDevice();
    delete ui;
}

void Dialog::initUI()
{
    setAttribute(Qt::WA_DeleteOnClose);

    setWindowTitle(Config::getInstance().getTitle());
#ifdef Q_OS_LINUX
    if (!qApp->windowIcon().isNull()) {
        setWindowIcon(qApp->windowIcon());
    }
#endif

    ui->bitRateEdit->setValidator(new QIntValidator(1, 99999, this));
    ui->presetConfigBtn->setVisible(false);

    // Populate the codec-mode combo. Index 0 is the static "Default (Auto)"
    // item from the .ui; every registered encoder preset is appended below it.
    for (const EncoderPreset &preset : EncoderPresetRegistry::all()) {
        ui->codecModeBox->addItem(preset.displayName);
    }

    ui->maxSizeBox->addItem("640");
    ui->maxSizeBox->addItem("720");
    ui->maxSizeBox->addItem("1080");
    ui->maxSizeBox->addItem("1280");
    ui->maxSizeBox->addItem("1920");
    ui->maxSizeBox->addItem(tr("original"));

    ui->videoSourceBox->addItem(tr("display"));
    ui->videoSourceBox->addItem(tr("camera"));
    ui->cameraFacingBox->addItem(tr("back"));
    ui->cameraFacingBox->addItem(tr("front"));

    ui->formatBox->addItem("mp4");
    ui->formatBox->addItem("mkv");

    ui->lockOrientationBox->addItem(tr("no lock"));
    ui->lockOrientationBox->addItem("0");
    ui->lockOrientationBox->addItem("90");
    ui->lockOrientationBox->addItem("180");
    ui->lockOrientationBox->addItem("270");
    ui->lockOrientationBox->setCurrentIndex(0);

    ui->decodeModeBox->addItem(tr("FFmpeg + OpenGL (Universal Default)"));
    ui->decodeModeBox->addItem(tr("VideoToolbox + Metal (Apple Silicon Only)"));
    ui->decodeModeBox->setCurrentIndex(0);

#ifndef Q_OS_MACOS
    ui->decodeModeLabel->hide();
    ui->decodeModeBox->hide();
#elif !defined(__arm64__)
    ui->decodeModeBox->removeItem(1);
#endif

    // 右键菜单兼容（加载历史前挂好）
    if (ui->deviceIpEdt->lineEdit()) {
        ui->deviceIpEdt->lineEdit()->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(ui->deviceIpEdt->lineEdit(), &QWidget::customContextMenuRequested,
                this, &Dialog::showIpEditMenu);
    }
    if (ui->devicePortEdt->lineEdit()) {
        ui->devicePortEdt->lineEdit()->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(ui->devicePortEdt->lineEdit(), &QWidget::customContextMenuRequested,
                this, &Dialog::showPortEditMenu);
    }

    initAdvancedDisplayUi();

    // ==================== 替换根布局为「顶栏 + 主体双栏」 ====================
    ui->horizontalLayout_11->removeWidget(ui->leftWidget);
    ui->horizontalLayout_11->removeWidget(ui->rightWidget);
    delete ui->horizontalLayout_11;

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // 1. 跨平台紧凑顶栏（38px）
    m_topTitleBar = new TopTitleBar(this);
    m_topTitleBar->setObjectName(QStringLiteral("topTitleBar"));
    m_topTitleBar->setProperty("topBar", true);
    m_topTitleBar->setFixedHeight(38);

    auto *topBarLayout = new QHBoxLayout(m_topTitleBar);
    topBarLayout->setSpacing(8);

    m_topStatusBadge = new QLabel(tr("0 devices online"), m_topTitleBar);
    m_topStatusBadge->setProperty("badgeTone", "muted");
    m_topStatusBadge->setFixedHeight(22);
    m_topStatusBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_topStatusBadge->setAlignment(Qt::AlignCenter);

    m_simpleModeBtn = new QPushButton(tr("Simple Mode"), m_topTitleBar);
    m_simpleModeBtn->setCursor(Qt::PointingHandCursor);
    m_simpleModeBtn->setFixedHeight(26);
    connect(m_simpleModeBtn, &QPushButton::clicked, this, [this]() {
        ui->useSingleModeCheck->setChecked(!ui->useSingleModeCheck->isChecked());
        on_useSingleModeCheck_clicked();
    });

    if (WindowChrome::supportsUnifiedTitleBar()) {
        topBarLayout->setContentsMargins(WindowChrome::leadingTrafficLightInset() + 8, 0, 12, 0);
        auto *titleLbl = new QLabel(Config::getInstance().getTitle(), m_topTitleBar);
        titleLbl->setProperty("sectionTitle", true);
        titleLbl->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        topBarLayout->addWidget(titleLbl, 0, Qt::AlignVCenter);

        const QString ver = QCoreApplication::applicationVersion();
        if (!ver.isEmpty()) {
            m_topVersionBadge = new QLabel(QStringLiteral("v%1").arg(ver), m_topTitleBar);
            m_topVersionBadge->setProperty("badgeTone", "muted");
            m_topVersionBadge->setFixedHeight(20);
            m_topVersionBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
            m_topVersionBadge->setAlignment(Qt::AlignCenter);
            topBarLayout->addWidget(m_topVersionBadge, 0, Qt::AlignVCenter);
        }
        topBarLayout->addStretch(1);
        topBarLayout->addWidget(m_topStatusBadge, 0, Qt::AlignVCenter);
        topBarLayout->addWidget(m_simpleModeBtn, 0, Qt::AlignVCenter);
    } else {
        topBarLayout->setContentsMargins(12, 0, 12, 0);
        topBarLayout->addWidget(m_topStatusBadge, 0, Qt::AlignVCenter);
        topBarLayout->addStretch(1);
        topBarLayout->addWidget(m_simpleModeBtn, 0, Qt::AlignVCenter);
    }
    rootLayout->addWidget(m_topTitleBar);

    // 2. 主体容器（左栏 + 右栏）
    auto *bodyWidget = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(bodyWidget);
    bodyLayout->setContentsMargins(10, 10, 10, 10);
    bodyLayout->setSpacing(10);
    bodyLayout->addWidget(ui->leftWidget, 0);
    bodyLayout->addWidget(ui->rightWidget, 1);
    rootLayout->addWidget(bodyWidget, 1);

    // ==================== 清理旧容器并重排左栏 ====================
    while (QLayoutItem *child = ui->verticalLayout_5->takeAt(0)) {
        if (child->widget()) {
            child->widget()->setParent(this);
        }
        delete child;
    }
    while (QLayoutItem *child = ui->verticalLayout_6->takeAt(0)) {
        if (child->widget()) {
            child->widget()->setParent(this);
        }
        delete child;
    }

    ui->verticalLayout_5->setContentsMargins(0, 0, 0, 0);
    ui->verticalLayout_5->setSpacing(8);
    ui->leftWidget->setFixedWidth(348);
    ui->leftWidget->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    // 2.1 一键快连行
    auto *quickConnectRow = new QHBoxLayout();
    quickConnectRow->setContentsMargins(0, 0, 0, 0);
    quickConnectRow->setSpacing(8);

    ui->usbConnectBtn->setText(tr("One-Click USB"));
    ui->usbConnectBtn->setProperty("btnRole", "primary");
    ui->usbConnectBtn->setFixedHeight(34);
    ui->usbConnectBtn->setCursor(Qt::PointingHandCursor);

    ui->wifiConnectBtn->setText(tr("One-Click Wi-Fi"));
    ui->wifiConnectBtn->setFixedHeight(34);
    ui->wifiConnectBtn->setCursor(Qt::PointingHandCursor);

    quickConnectRow->addWidget(ui->usbConnectBtn, 1);
    quickConnectRow->addWidget(ui->wifiConnectBtn, 1);
    ui->verticalLayout_5->addLayout(quickConnectRow, 0);

    // 2.2 在线设备列表卡片（stretch = 1）
    auto *devicesCard = new QFrame(ui->leftWidget);
    devicesCard->setProperty("card", true);
    devicesCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *devicesCardLayout = new QVBoxLayout(devicesCard);
    devicesCardLayout->setContentsMargins(8, 8, 8, 8);
    devicesCardLayout->setSpacing(6);

    auto *devicesHeaderRow = new QHBoxLayout();
    devicesHeaderRow->setContentsMargins(2, 0, 2, 0);
    devicesHeaderRow->setSpacing(6);

    auto *devicesTitleLbl = new QLabel(tr("Online Devices"), devicesCard);
    devicesTitleLbl->setProperty("sectionTitle", true);
    m_deviceCountBadge = new QLabel(QStringLiteral("0"), devicesCard);
    m_deviceCountBadge->setProperty("badgeTone", "muted");
    m_deviceCountBadge->setFixedHeight(20);
    m_deviceCountBadge->setMinimumWidth(22);
    m_deviceCountBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_deviceCountBadge->setAlignment(Qt::AlignCenter);

    ui->autoUpdatecheckBox->setText(tr("Auto Refresh"));
    m_deviceHeaderRefreshBtn = new QToolButton(devicesCard);
    m_deviceHeaderRefreshBtn->setProperty("btnRole", "icon");
    m_deviceHeaderRefreshBtn->setFixedSize(24, 24);
    m_deviceHeaderRefreshBtn->setCursor(Qt::PointingHandCursor);
    m_deviceHeaderRefreshBtn->setToolTip(tr("Refresh Devices"));
    connect(m_deviceHeaderRefreshBtn, &QToolButton::clicked, this, &Dialog::on_updateDevice_clicked);

    devicesHeaderRow->addWidget(devicesTitleLbl, 0, Qt::AlignVCenter);
    devicesHeaderRow->addWidget(m_deviceCountBadge, 0, Qt::AlignVCenter);
    devicesHeaderRow->addStretch(1);
    devicesHeaderRow->addWidget(ui->autoUpdatecheckBox, 0, Qt::AlignVCenter);
    devicesHeaderRow->addWidget(m_deviceHeaderRefreshBtn, 0, Qt::AlignVCenter);
    devicesCardLayout->addLayout(devicesHeaderRow, 0);

    m_deviceListPanel = new DeviceListPanel(devicesCard);
    devicesCardLayout->addWidget(m_deviceListPanel, 1);

    connect(m_deviceListPanel, &DeviceListPanel::currentDeviceChanged,
            this, &Dialog::onDevicePanelSelectionChanged);
    connect(m_deviceListPanel, &DeviceListPanel::deviceDoubleClicked,
            this, &Dialog::onDevicePanelDoubleClicked);
    connect(m_deviceListPanel, &DeviceListPanel::refreshRequested,
            this, &Dialog::on_updateDevice_clicked);
    connect(m_deviceListPanel, &DeviceListPanel::countsChanged,
            this, &Dialog::onDeviceCountsChanged);

    ui->verticalLayout_5->addWidget(devicesCard, 1);

    // 2.3 设备与服务控制卡片（贴底）
    auto *controlCard = new QFrame(ui->leftWidget);
    controlCard->setProperty("card", true);
    controlCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *controlLayout = new QVBoxLayout(controlCard);
    controlLayout->setContentsMargins(10, 9, 10, 9);
    controlLayout->setSpacing(7);

    auto *controlTitleLbl = new QLabel(tr("Device & Service Control"), controlCard);
    controlTitleLbl->setProperty("sectionTitle", true);
    controlLayout->addWidget(controlTitleLbl);

    auto *nameRow = new QHBoxLayout();
    nameRow->setContentsMargins(0, 0, 0, 0);
    nameRow->setSpacing(6);
    auto *nameLbl = makeFieldLabel(tr("Name"), controlCard);
    nameLbl->setFixedWidth(42);
    ui->userNameEdt->setPlaceholderText(tr("Device nickname"));
    ui->updateNameBtn->setText(tr("Update Name"));
    ui->updateNameBtn->setCursor(Qt::PointingHandCursor);
    nameRow->addWidget(nameLbl);
    nameRow->addWidget(ui->userNameEdt, 1);
    nameRow->addWidget(ui->updateNameBtn);
    controlLayout->addLayout(nameRow);

    auto *serialRow = new QHBoxLayout();
    serialRow->setContentsMargins(0, 0, 0, 0);
    serialRow->setSpacing(6);
    auto *serialLbl = makeFieldLabel(tr("Serial"), controlCard);
    serialLbl->setFixedWidth(42);
    ui->serialBox->setMinimumWidth(0);
    ui->serialBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    serialRow->addWidget(serialLbl);
    serialRow->addWidget(ui->serialBox, 1);
    controlLayout->addLayout(serialRow);

    auto *primaryActionRow = new QHBoxLayout();
    primaryActionRow->setContentsMargins(0, 0, 0, 0);
    primaryActionRow->setSpacing(6);
    ui->startServerBtn->setText(tr("Start Service"));
    ui->startServerBtn->setProperty("btnRole", "primary");
    ui->startServerBtn->setCursor(Qt::PointingHandCursor);
    ui->stopServerBtn->setText(tr("Stop Service"));
    ui->stopServerBtn->setCursor(Qt::PointingHandCursor);
    ui->stopAllServerBtn->setText(tr("Stop All"));
    ui->stopAllServerBtn->setCursor(Qt::PointingHandCursor);
    primaryActionRow->addWidget(ui->startServerBtn, 1);
    primaryActionRow->addWidget(ui->stopServerBtn, 1);
    primaryActionRow->addWidget(ui->stopAllServerBtn, 1);
    controlLayout->addLayout(primaryActionRow);

    auto *utilActionRow = new QHBoxLayout();
    utilActionRow->setContentsMargins(0, 0, 0, 0);
    utilActionRow->setSpacing(6);
    ui->getIPBtn->setText(tr("Get Device IP"));
    ui->getIPBtn->setCursor(Qt::PointingHandCursor);
    ui->startAdbdBtn->setText(tr("Start adbd"));
    ui->startAdbdBtn->setCursor(Qt::PointingHandCursor);
    ui->updateDevice->setText(tr("Refresh Devices"));
    ui->updateDevice->setCursor(Qt::PointingHandCursor);
    utilActionRow->addWidget(ui->getIPBtn, 1);
    utilActionRow->addWidget(ui->startAdbdBtn, 1);
    utilActionRow->addWidget(ui->updateDevice, 1);
    controlLayout->addLayout(utilActionRow);

    controlLayout->addWidget(makeHorizontalDivider(controlCard));

    auto *audioActionRow = new QHBoxLayout();
    audioActionRow->setContentsMargins(0, 0, 0, 0);
    audioActionRow->setSpacing(6);
    ui->installSndcpyBtn->setText(tr("Install sndcpy"));
    ui->installSndcpyBtn->setCursor(Qt::PointingHandCursor);
    ui->startAudioBtn->setText(tr("Start Audio"));
    ui->startAudioBtn->setCursor(Qt::PointingHandCursor);
    ui->stopAudioBtn->setText(tr("Stop Audio"));
    ui->stopAudioBtn->setCursor(Qt::PointingHandCursor);
    audioActionRow->addWidget(ui->installSndcpyBtn, 1);
    audioActionRow->addWidget(ui->startAudioBtn, 1);
    audioActionRow->addWidget(ui->stopAudioBtn, 1);
    controlLayout->addLayout(audioActionRow);

    ui->verticalLayout_5->addWidget(controlCard, 0);

    // 2.4 无线连接卡片（贴底）
    auto *wirelessCard = new QFrame(ui->leftWidget);
    wirelessCard->setProperty("card", true);
    wirelessCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *wirelessLayout = new QVBoxLayout(wirelessCard);
    wirelessLayout->setContentsMargins(10, 9, 10, 9);
    wirelessLayout->setSpacing(7);

    auto *wirelessHeaderRow = new QHBoxLayout();
    wirelessHeaderRow->setContentsMargins(0, 0, 0, 0);
    wirelessHeaderRow->setSpacing(6);
    auto *wirelessTitleLbl = new QLabel(tr("Wireless Connection"), wirelessCard);
    wirelessTitleLbl->setProperty("sectionTitle", true);
    auto *wirelessSubLbl = new QLabel(tr("IP : Port"), wirelessCard);
    wirelessSubLbl->setProperty("textTone", "dim");

    m_clearHistoryBtn = new QToolButton(wirelessCard);
    m_clearHistoryBtn->setProperty("btnRole", "ghost");
    m_clearHistoryBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_clearHistoryBtn->setPopupMode(QToolButton::InstantPopup);
    m_clearHistoryBtn->setText(tr("Clear History"));
    m_clearHistoryBtn->setCursor(Qt::PointingHandCursor);

    m_clearHistoryMenu = new QMenu(m_clearHistoryBtn);
    m_clearIpHistoryAction = m_clearHistoryMenu->addAction(tr("Clear IP History (%1)").arg(0));
    m_clearPortHistoryAction = m_clearHistoryMenu->addAction(tr("Clear Port History (%1)").arg(0));
    m_clearHistoryMenu->addSeparator();
    m_clearAllHistoryAction = m_clearHistoryMenu->addAction(tr("Clear All Wireless History"));
    m_clearHistoryBtn->setMenu(m_clearHistoryMenu);

    connect(m_clearIpHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearIpHistory();
        loadIpHistory();
    });
    connect(m_clearPortHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearPortHistory();
        loadPortHistory();
    });
    connect(m_clearAllHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearIpHistory();
        Config::getInstance().clearPortHistory();
        loadIpHistory();
        loadPortHistory();
    });

    wirelessHeaderRow->addWidget(wirelessTitleLbl);
    wirelessHeaderRow->addWidget(wirelessSubLbl);
    wirelessHeaderRow->addStretch(1);
    wirelessHeaderRow->addWidget(m_clearHistoryBtn);
    wirelessLayout->addLayout(wirelessHeaderRow);

    auto *wirelessInputRow = new QHBoxLayout();
    wirelessInputRow->setContentsMargins(0, 0, 0, 0);
    wirelessInputRow->setSpacing(6);
    ui->deviceIpEdt->setMinimumWidth(110);
    ui->deviceIpEdt->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *colonLbl = new QLabel(QStringLiteral(":"), wirelessCard);
    colonLbl->setProperty("textTone", "dim");
    ui->devicePortEdt->setMinimumWidth(86);
    ui->devicePortEdt->setMaximumWidth(96);
    wirelessInputRow->addWidget(ui->deviceIpEdt, 1);
    wirelessInputRow->addWidget(colonLbl, 0);
    wirelessInputRow->addWidget(ui->devicePortEdt, 0);
    wirelessLayout->addLayout(wirelessInputRow);

    auto *wirelessActionRow = new QHBoxLayout();
    wirelessActionRow->setContentsMargins(0, 0, 0, 0);
    wirelessActionRow->setSpacing(6);
    ui->wirelessConnectBtn->setText(tr("Wireless Connect"));
    ui->wirelessConnectBtn->setProperty("btnRole", "primary");
    ui->wirelessConnectBtn->setCursor(Qt::PointingHandCursor);
    ui->wirelessDisConnectBtn->setText(tr("Wireless Disconnect"));
    ui->wirelessDisConnectBtn->setCursor(Qt::PointingHandCursor);
    wirelessActionRow->addWidget(ui->wirelessConnectBtn, 1);
    wirelessActionRow->addWidget(ui->wirelessDisConnectBtn, 1);
    wirelessLayout->addLayout(wirelessActionRow);

    ui->verticalLayout_5->addWidget(wirelessCard, 0);

    // 加载历史记录并刷新「清理历史」菜单状态
    loadIpHistory();
    loadPortHistory();

    // ==================== 3. 重排右栏：3 分段式 Tab ====================
    ui->verticalLayout_6->setContentsMargins(0, 0, 0, 0);
    ui->verticalLayout_6->setSpacing(0);
    ui->rightWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *segBarRow = new QHBoxLayout();
    segBarRow->setContentsMargins(0, 0, 0, 0);
    segBarRow->setSpacing(0);

    m_segmentedBar = new QFrame(ui->rightWidget);
    m_segmentedBar->setProperty("segmentedBar", true);
    m_segmentedBar->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto *segBarLayout = new QHBoxLayout(m_segmentedBar);
    segBarLayout->setContentsMargins(4, 4, 4, 4);
    segBarLayout->setSpacing(4);

    m_tabButtonGroup = new QButtonGroup(this);
    m_tabButtonGroup->setExclusive(true);

    const QString tabTitles[3] = {
        tr("Start Config"),
        tr("Advanced Display"),
        tr("Application Config")
    };
    for (int i = 0; i < 3; ++i) {
        auto *tabBtn = new QPushButton(tabTitles[i], m_segmentedBar);
        tabBtn->setProperty("btnRole", "segTab");
        tabBtn->setCheckable(true);
        tabBtn->setCursor(Qt::PointingHandCursor);
        m_tabButtons[i] = tabBtn;
        m_tabButtonGroup->addButton(tabBtn, i);
        segBarLayout->addWidget(tabBtn);
        connect(tabBtn, &QPushButton::clicked, this, [this, i]() {
            if (m_configTabs && m_configTabs->currentIndex() != i) {
                m_configTabs->setCurrentIndex(i);
            }
        });
    }
    m_tabButtons[0]->setChecked(true);

    segBarRow->addWidget(m_segmentedBar, 0, Qt::AlignLeft);
    segBarRow->addStretch(1);
    ui->verticalLayout_6->addLayout(segBarRow, 0);

    m_configTabs = new QTabWidget(ui->rightWidget);
    m_configTabs->setProperty("segmentedTabs", true);
    m_configTabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_configTabs->tabBar()->hide();
    connect(m_configTabs, &QTabWidget::currentChanged, this, [this](int idx) {
        if (idx >= 0 && idx < 3 && m_tabButtons[idx]) {
            m_tabButtons[idx]->setChecked(true);
        }
        refreshThemeVisuals();
    });

    // ---------- Tab 1: 启动配置（AdbSplitter 上下双区） ----------
    auto *startConfigPage = new QWidget(m_configTabs);
    auto *startConfigLayout = new QVBoxLayout(startConfigPage);
    startConfigLayout->setContentsMargins(0, 0, 0, 0);
    startConfigLayout->setSpacing(0);

    m_adbSplitter = new AdbSplitter(Qt::Vertical, startConfigPage);
    connect(m_adbSplitter, &AdbSplitter::handleDoubleClicked,
            this, &Dialog::onAdbSplitterDoubleClicked);

    // 上半区：可滚动外框（默认完整显示无滚动条，向上拖拽可压缩滚动防裁切）
    m_startConfigTopScroll = new QScrollArea(m_adbSplitter);
    m_startConfigTopScroll->setWidgetResizable(true);
    m_startConfigTopScroll->setFrameShape(QFrame::NoFrame);
    m_startConfigTopScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_startConfigTopScroll->setMinimumHeight(100);
    m_startConfigTopScroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_startConfigCardsWidget = new QWidget(m_startConfigTopScroll);
    auto *topCardsLayout = new QVBoxLayout(m_startConfigCardsWidget);
    topCardsLayout->setContentsMargins(0, 0, 0, 0);
    topCardsLayout->setSpacing(8);

    // 卡片 1：画面与编解码配置
    auto *videoCard = new QFrame(m_startConfigCardsWidget);
    videoCard->setProperty("card", true);
    auto *videoCardLayout = new QVBoxLayout(videoCard);
    videoCardLayout->setContentsMargins(10, 8, 10, 8);
    videoCardLayout->setSpacing(6);

    auto *videoTitleLbl = new QLabel(tr("Video & Codec Configuration"), videoCard);
    videoTitleLbl->setProperty("sectionTitle", true);
    videoCardLayout->addWidget(videoTitleLbl);

    auto *videoGrid = new QGridLayout();
    videoGrid->setContentsMargins(0, 0, 0, 0);
    videoGrid->setHorizontalSpacing(8);
    videoGrid->setVerticalSpacing(6);

    // Row 0: 视频源 | 摄像头 + 刷新
    auto *videoSrcLbl = makeFieldLabel(tr("Video Source"), videoCard);
    ui->cameraFacingLabel->setText(tr("Camera"));
    ui->cameraFacingLabel->setProperty("textTone", "sub");
    ui->refreshCameraBtn->setText(tr("Refresh"));
    ui->refreshCameraBtn->setCursor(Qt::PointingHandCursor);

    auto *cameraRow = new QHBoxLayout();
    cameraRow->setContentsMargins(0, 0, 0, 0);
    cameraRow->setSpacing(6);
    cameraRow->addWidget(ui->cameraFacingBox, 1);
    cameraRow->addWidget(ui->refreshCameraBtn, 0);

    videoGrid->addWidget(videoSrcLbl, 0, 0);
    videoGrid->addWidget(ui->videoSourceBox, 0, 1);
    videoGrid->addWidget(ui->cameraFacingLabel, 0, 2);
    videoGrid->addLayout(cameraRow, 0, 3);

    // Row 1: 比特率 | 最大尺寸
    auto *bitRateLbl = makeFieldLabel(tr("Bit Rate"), videoCard);
    auto *bitRateRow = new QHBoxLayout();
    bitRateRow->setContentsMargins(0, 0, 0, 0);
    bitRateRow->setSpacing(6);
    ui->bitRateEdit->setMinimumWidth(64);
    bitRateRow->addWidget(ui->bitRateEdit, 1);
    bitRateRow->addWidget(ui->bitRateBox, 0);

    auto *maxSizeLbl = makeFieldLabel(tr("Max Size"), videoCard);
    videoGrid->addWidget(bitRateLbl, 1, 0);
    videoGrid->addLayout(bitRateRow, 1, 1);
    videoGrid->addWidget(maxSizeLbl, 1, 2);
    videoGrid->addWidget(ui->maxSizeBox, 1, 3);

    // Row 2: 录屏格式 | 锁定方向
    auto *formatLbl = makeFieldLabel(tr("Record Format"), videoCard);
    auto *orientLbl = makeFieldLabel(tr("Lock Orientation"), videoCard);
    videoGrid->addWidget(formatLbl, 2, 0);
    videoGrid->addWidget(ui->formatBox, 2, 1);
    videoGrid->addWidget(orientLbl, 2, 2);
    videoGrid->addWidget(ui->lockOrientationBox, 2, 3);

    int nextRow = 3;
#ifdef Q_OS_MACOS
    ui->decodeModeLabel->setText(tr("Decode Mode"));
    ui->decodeModeLabel->setProperty("textTone", "sub");
    videoGrid->addWidget(ui->decodeModeLabel, nextRow, 0);
    videoGrid->addWidget(ui->decodeModeBox, nextRow, 1, 1, 3);
    ++nextRow;
#endif

    // Codec Mode Row
    auto *codecModeLbl = makeFieldLabel(tr("Codec Mode"), videoCard);
    auto *codecRow = new QHBoxLayout();
    codecRow->setContentsMargins(0, 0, 0, 0);
    codecRow->setSpacing(6);
    ui->presetConfigBtn->setText(tr("Encoder Settings..."));
    ui->presetConfigBtn->setCursor(Qt::PointingHandCursor);
    codecRow->addWidget(ui->codecModeBox, 1);
    codecRow->addWidget(ui->presetConfigBtn, 0);
    videoGrid->addWidget(codecModeLbl, nextRow, 0);
    videoGrid->addLayout(codecRow, nextRow, 1, 1, 3);

    videoGrid->setColumnStretch(1, 1);
    videoGrid->setColumnStretch(3, 1);
    videoCardLayout->addLayout(videoGrid);
    topCardsLayout->addWidget(videoCard);

    // 卡片 2：录屏、键鼠脚本与 2x5 微卡片复选框
    auto *optionsCard = new QFrame(m_startConfigCardsWidget);
    optionsCard->setProperty("card", true);
    auto *optionsCardLayout = new QVBoxLayout(optionsCard);
    optionsCardLayout->setContentsMargins(10, 8, 10, 8);
    optionsCardLayout->setSpacing(6);

    auto *optionsTitleLbl = new QLabel(tr("Recording, Keymap & Runtime Options"), optionsCard);
    optionsTitleLbl->setProperty("sectionTitle", true);
    optionsCardLayout->addWidget(optionsTitleLbl);

    auto *recordPathRow = new QHBoxLayout();
    recordPathRow->setContentsMargins(0, 0, 0, 0);
    recordPathRow->setSpacing(6);
    auto *recordPathLbl = makeFieldLabel(tr("Record Path"), optionsCard);
    ui->recordPathEdt->setPlaceholderText(tr("Select recording output directory..."));
    ui->selectRecordPathBtn->setText(tr("Select Path"));
    ui->selectRecordPathBtn->setCursor(Qt::PointingHandCursor);
    recordPathRow->addWidget(recordPathLbl);
    recordPathRow->addWidget(ui->recordPathEdt, 1);
    recordPathRow->addWidget(ui->selectRecordPathBtn, 0);
    optionsCardLayout->addLayout(recordPathRow);

    auto *scriptRow = new QHBoxLayout();
    scriptRow->setContentsMargins(0, 0, 0, 0);
    scriptRow->setSpacing(6);
    auto *scriptLbl = makeFieldLabel(tr("Keymap Script"), optionsCard);
    ui->refreshGameScriptBtn->setText(tr("Refresh Script"));
    ui->refreshGameScriptBtn->setCursor(Qt::PointingHandCursor);
    ui->applyScriptBtn->setText(tr("Apply"));
    ui->applyScriptBtn->setCursor(Qt::PointingHandCursor);
    scriptRow->addWidget(scriptLbl);
    scriptRow->addWidget(ui->gameBox, 1);
    scriptRow->addWidget(ui->refreshGameScriptBtn, 0);
    scriptRow->addWidget(ui->applyScriptBtn, 0);
    optionsCardLayout->addLayout(scriptRow);

    auto *checksGrid = new QGridLayout();
    checksGrid->setContentsMargins(0, 2, 0, 0);
    checksGrid->setHorizontalSpacing(5);
    checksGrid->setVerticalSpacing(5);

    QCheckBox *checkCards[10] = {
        ui->fpsCheck,
        ui->recordScreenCheck,
        ui->notDisplayCheck,
        ui->alwaysTopCheck,
        ui->useReverseCheck,
        ui->closeScreenCheck,
        ui->framelessCheck,
        ui->stayAwakeCheck,
        ui->showToolbar,
        ui->quitOnCloseCheck
    };
    for (int i = 0; i < 10; ++i) {
        checkCards[i]->setProperty("checkCard", true);
        checkCards[i]->setCursor(Qt::PointingHandCursor);
        checkCards[i]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        checksGrid->addWidget(checkCards[i], i / 5, i % 5);
    }
    for (int col = 0; col < 5; ++col) {
        checksGrid->setColumnStretch(col, 1);
    }
    optionsCardLayout->addLayout(checksGrid);
    topCardsLayout->addWidget(optionsCard);

    m_startConfigTopScroll->setWidget(m_startConfigCardsWidget);
    m_adbSplitter->addWidget(m_startConfigTopScroll);

    // 下半区：ADB 命令与日志卡片
    m_adbCard = new QFrame(m_adbSplitter);
    m_adbCard->setProperty("card", true);
    m_adbCard->setMinimumHeight(110);
    m_adbCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *adbCardLayout = new QVBoxLayout(m_adbCard);
    adbCardLayout->setContentsMargins(0, 0, 0, 0);
    adbCardLayout->setSpacing(0);

    m_adbHeaderWidget = new QWidget(m_adbCard);
    m_adbHeaderWidget->setFixedHeight(32);
    auto *adbHeaderLayout = new QHBoxLayout(m_adbHeaderWidget);
    adbHeaderLayout->setContentsMargins(8, 0, 8, 0);
    adbHeaderLayout->setSpacing(6);

    m_adbCollapseBtn = new QToolButton(m_adbHeaderWidget);
    m_adbCollapseBtn->setProperty("btnRole", "icon");
    m_adbCollapseBtn->setFixedSize(22, 22);
    m_adbCollapseBtn->setCursor(Qt::PointingHandCursor);
    m_adbCollapseBtn->setToolTip(tr("Collapse / Expand ADB Panel"));
    connect(m_adbCollapseBtn, &QToolButton::clicked, this, &Dialog::toggleAdbCollapsed);

    m_adbTitleIconLabel = new QLabel(m_adbHeaderWidget);
    m_adbTitleIconLabel->setFixedSize(14, 14);
    auto *adbTitleLbl = new QLabel(tr("ADB Command & Log"), m_adbHeaderWidget);
    adbTitleLbl->setProperty("sectionTitle", true);

    m_adbMaximizeBtn = new QToolButton(m_adbHeaderWidget);
    m_adbMaximizeBtn->setProperty("btnRole", "icon");
    m_adbMaximizeBtn->setFixedSize(24, 24);
    m_adbMaximizeBtn->setCursor(Qt::PointingHandCursor);
    m_adbMaximizeBtn->setToolTip(tr("Maximize ADB Panel"));
    connect(m_adbMaximizeBtn, &QToolButton::clicked, this, &Dialog::toggleAdbMaximized);

    adbHeaderLayout->addWidget(m_adbCollapseBtn);
    adbHeaderLayout->addWidget(m_adbTitleIconLabel);
    adbHeaderLayout->addWidget(adbTitleLbl);
    adbHeaderLayout->addStretch(1);
    adbHeaderLayout->addWidget(m_adbMaximizeBtn);
    adbCardLayout->addWidget(m_adbHeaderWidget);

    m_adbBodyWidget = new QWidget(m_adbCard);
    auto *adbBodyLayout = new QVBoxLayout(m_adbBodyWidget);
    adbBodyLayout->setContentsMargins(10, 4, 10, 8);
    adbBodyLayout->setSpacing(6);

    auto *adbCmdRow = new QHBoxLayout();
    adbCmdRow->setContentsMargins(0, 0, 0, 0);
    adbCmdRow->setSpacing(6);
    ui->adbCommandBtn->setText(tr("Execute"));
    ui->adbCommandBtn->setProperty("btnRole", "primary");
    ui->adbCommandBtn->setCursor(Qt::PointingHandCursor);
    ui->stopAdbBtn->setText(tr("Terminate"));
    ui->stopAdbBtn->setCursor(Qt::PointingHandCursor);
    ui->clearOut->setText(tr("Clear"));
    ui->clearOut->setCursor(Qt::PointingHandCursor);
    adbCmdRow->addWidget(ui->adbCommandEdt, 1);
    adbCmdRow->addWidget(ui->adbCommandBtn);
    adbCmdRow->addWidget(ui->stopAdbBtn);
    adbCmdRow->addWidget(ui->clearOut);
    adbBodyLayout->addLayout(adbCmdRow);

    QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    monoFont.setPointSize(11);
    ui->outEdit->setFont(monoFont);
    ui->outEdit->setReadOnly(true);
    ui->outEdit->setPlaceholderText(tr("ADB command output and runtime logs will appear here..."));
    ui->outEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->outEdit->setMinimumHeight(72);
    adbBodyLayout->addWidget(ui->outEdit, 1);

    adbCardLayout->addWidget(m_adbBodyWidget, 1);
    m_adbSplitter->addWidget(m_adbCard);

    // 拉伸窗口时新增高度全部分配给下方 ADB 日志区
    m_adbSplitter->setStretchFactor(0, 0);
    m_adbSplitter->setStretchFactor(1, 1);

    startConfigLayout->addWidget(m_adbSplitter, 1);

    // ---------- Tab 2: 高级显示 ----------
    auto *advancedDisplayPage = new QWidget(m_configTabs);
    auto *advancedDisplayPageLayout = new QVBoxLayout(advancedDisplayPage);
    advancedDisplayPageLayout->setContentsMargins(0, 0, 0, 0);
    auto *displayScroll = new QScrollArea(advancedDisplayPage);
    displayScroll->setWidgetResizable(true);
    displayScroll->setFrameShape(QFrame::NoFrame);
    auto *displayScrollContent = new QWidget(displayScroll);
    auto *advancedDisplayLayout = new QVBoxLayout(displayScrollContent);
    advancedDisplayLayout->setContentsMargins(0, 0, 0, 0);
    advancedDisplayLayout->setSpacing(8);
    advancedDisplayLayout->addWidget(m_advancedDisplayGroup);
    advancedDisplayLayout->addStretch(1);
    displayScroll->setWidget(displayScrollContent);
    advancedDisplayPageLayout->addWidget(displayScroll);

    // ---------- Tab 3: 应用配置 ----------
    auto *advancedConfigPage = new QWidget(m_configTabs);
    initAdvancedConfigUi(advancedConfigPage);

    m_configTabs->addTab(startConfigPage, tr("Start Config"));
    m_configTabs->addTab(advancedDisplayPage, tr("Advanced Display"));
    m_configTabs->addTab(advancedConfigPage, tr("Application Config"));
    ui->verticalLayout_6->addWidget(m_configTabs, 1);

    // 隐藏已抽空复用的旧 .ui 容器（保留指针与 connectSlotsByName 完整性）
    ui->useSingleModeCheck->hide();
    ui->connectedPhoneList->hide();
    ui->simpleGroupBox->hide();
    ui->usbGroupBox->hide();
    ui->wirelessGroupBox->hide();
    ui->configGroupBox->hide();
    ui->adbGroupBox->hide();

    for (QComboBox *comboBox : findChildren<QComboBox *>()) {
        ThemeManager::polishComboBox(comboBox);
    }

    setMinimumSize(900, 640);
    resize(1040, 700);
}

void Dialog::initAdvancedDisplayUi()
{
    m_advancedDisplayGroup = new QGroupBox(tr("Advanced display"), this);
    m_advancedDisplayGroup->setCheckable(true);
    m_advancedDisplayGroup->setChecked(false);
    auto *layout = new QFormLayout(m_advancedDisplayGroup);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_displayModeBox = new QComboBox(m_advancedDisplayGroup);
    m_displayModeBox->addItem(tr("Primary display"));
    m_displayModeBox->addItem(tr("Existing display ID"));
    m_displayModeBox->addItem(tr("New virtual display"));
    layout->addRow(tr("Display mode"), m_displayModeBox);

    m_displayIdEdit = new QLineEdit(m_advancedDisplayGroup);
    m_displayIdEdit->setPlaceholderText("1");
    layout->addRow(tr("Display ID"), m_displayIdEdit);

    m_newDisplayEdit = new QLineEdit(m_advancedDisplayGroup);
    m_newDisplayEdit->setPlaceholderText("1920x1080/240");
    layout->addRow(tr("Virtual size / DPI"), m_newDisplayEdit);

    m_cropEdit = new QLineEdit(m_advancedDisplayGroup);
    m_cropEdit->setPlaceholderText("width:height:x:y");
    layout->addRow(tr("Crop"), m_cropEdit);

    m_flexDisplayCheck = new QCheckBox(tr("Resize virtual display with window"), m_advancedDisplayGroup);
    layout->addRow(m_flexDisplayCheck);
    m_displayImePolicyBox = new QComboBox(m_advancedDisplayGroup);
    m_displayImePolicyBox->addItem(tr("Server default"), "");
    m_displayImePolicyBox->addItem("local", "local");
    m_displayImePolicyBox->addItem("fallback", "fallback");
    m_displayImePolicyBox->addItem("hide", "hide");
    layout->addRow(tr("IME policy"), m_displayImePolicyBox);
    m_vdSystemDecorationsCheck = new QCheckBox(tr("Show system decorations"), m_advancedDisplayGroup);
    m_vdSystemDecorationsCheck->setChecked(true);
    layout->addRow(m_vdSystemDecorationsCheck);
    m_vdDestroyContentCheck = new QCheckBox(tr("Destroy content on close"), m_advancedDisplayGroup);
    m_vdDestroyContentCheck->setChecked(true);
    layout->addRow(m_vdDestroyContentCheck);
    m_keepActiveCheck = new QCheckBox(tr("Keep device active"), m_advancedDisplayGroup);
    layout->addRow(m_keepActiveCheck);
    auto *startAppWidget = new QWidget(m_advancedDisplayGroup);
    auto *startAppLayout = new QHBoxLayout(startAppWidget);
    startAppLayout->setContentsMargins(0, 0, 0, 0);
    m_startAppBox = new QComboBox(startAppWidget);
    m_startAppBox->setEditable(true);
    m_startAppBox->setInsertPolicy(QComboBox::NoInsert);
    m_startAppBox->setPlaceholderText("com.android.settings");
    m_startAppBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_refreshAppsBtn = new QPushButton(tr("refresh"), startAppWidget);
    m_refreshAppsBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    startAppLayout->addWidget(m_startAppBox);
    startAppLayout->addWidget(m_refreshAppsBtn);
    layout->addRow(tr("Start app"), startAppWidget);

    connect(m_displayModeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &Dialog::updateAdvancedDisplayUi);
    connect(m_flexDisplayCheck, &QCheckBox::toggled, this, &Dialog::updateAdvancedDisplayUi);
    connect(m_refreshAppsBtn, &QPushButton::clicked, this, &Dialog::refreshApps);
    updateAdvancedDisplayUi();
}

void Dialog::initAdvancedConfigUi(QWidget *parent)
{
    auto *pageLayout = new QVBoxLayout(parent);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto *scrollArea = new QScrollArea(parent);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scrollArea);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);

    auto *card = new QFrame(content);
    card->setProperty("card", true);
    auto *cardOuterLayout = new QVBoxLayout(card);
    cardOuterLayout->setContentsMargins(12, 10, 12, 12);
    cardOuterLayout->setSpacing(10);

    auto *cardTitleLbl = new QLabel(tr("Application configuration"), card);
    cardTitleLbl->setProperty("sectionTitle", true);
    cardOuterLayout->addWidget(cardTitleLbl);

    auto *layout = new QFormLayout();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_configThemeBox = new QComboBox(card);
    m_configThemeBox->addItem(tr("Pro Dark"), "dark");
    m_configThemeBox->addItem(tr("Pro Light"), "light");
    m_configThemeBox->setToolTip(tr("Takes effect immediately."));
    connect(m_configThemeBox, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        const QString theme = m_configThemeBox->itemData(index).toString();
        if (!Config::getInstance().setTheme(theme)) {
            StyledMessageBox::warning(this, tr("Save failed"), tr("Unable to save config.ini."));
            const int curIdx = m_configThemeBox->findData(ThemeManager::instance().themeName());
            if (curIdx >= 0) {
                m_configThemeBox->blockSignals(true);
                m_configThemeBox->setCurrentIndex(curIdx);
                m_configThemeBox->blockSignals(false);
            }
            return;
        }
        ThemeManager::instance().applyTheme(theme);
    });
    layout->addRow(tr("Theme"), m_configThemeBox);

    m_configLanguageBox = new QComboBox(card);
    m_configLanguageBox->addItem(tr("Automatic"), "Auto");
    m_configLanguageBox->addItem("简体中文", "zh_CN");
    m_configLanguageBox->addItem("English", "en_US");
    m_configLanguageBox->addItem("日本語", "ja_JP");
    m_configLanguageBox->addItem("한국어", "ko_KR");
    layout->addRow(tr("Language"), m_configLanguageBox);

    m_configTitleEdit = new QLineEdit(card);
    layout->addRow(tr("Window title"), m_configTitleEdit);

    m_configPushPathEdit = new QLineEdit(card);
    m_configPushPathEdit->setPlaceholderText("/sdcard/");
    layout->addRow(tr("Push file path"), m_configPushPathEdit);

    m_configMaxFpsSpin = new QSpinBox(card);
    m_configMaxFpsSpin->setRange(0, 1000);
    m_configMaxFpsSpin->setSpecialValueText(tr("Unlimited"));
    layout->addRow(tr("Maximum FPS"), m_configMaxFpsSpin);

    m_configRenderExpiredCheck = new QCheckBox(tr("Render expired video frames"), card);
    layout->addRow(m_configRenderExpiredCheck);

    m_configAutoDiscoverWirelessCheck = new QCheckBox(tr("Auto-discover wireless debugging devices (mDNS)"), card);
    m_configAutoDiscoverWirelessCheck->setToolTip(tr("Takes effect immediately after saving."));
    layout->addRow(m_configAutoDiscoverWirelessCheck);

    m_configOpenGlBox = new QComboBox(card);
    m_configOpenGlBox->addItem(tr("Automatic"), -1);
    m_configOpenGlBox->addItem(tr("Software OpenGL"), 0);
    m_configOpenGlBox->addItem(tr("OpenGL ES"), 1);
    m_configOpenGlBox->addItem(tr("Desktop OpenGL"), 2);
    m_configOpenGlBox->setToolTip(tr("Takes effect after restarting QtScrcpy."));
    layout->addRow(tr("OpenGL backend"), m_configOpenGlBox);

    m_configServerPathEdit = new QLineEdit(card);
    m_configServerPathEdit->setPlaceholderText("/data/local/tmp/scrcpy-server.jar");
    layout->addRow(tr("Device server path"), m_configServerPathEdit);

    m_configAdbPathEdit = new QLineEdit(card);
    m_configAdbPathEdit->setPlaceholderText(tr("Use bundled ADB"));
    layout->addRow(tr("ADB executable"), m_configAdbPathEdit);

    m_configCodecOptionsEdit = new QLineEdit(card);
    m_configCodecOptionsEdit->setPlaceholderText("profile=1,level=2");
    layout->addRow(tr("Codec options"), m_configCodecOptionsEdit);

    m_configCodecNameEdit = new QLineEdit(card);
    m_configCodecNameEdit->setPlaceholderText("OMX.qcom.video.encoder.avc");
    layout->addRow(tr("Codec name"), m_configCodecNameEdit);

    m_configLogLevelBox = new QComboBox(card);
    m_configLogLevelBox->addItem("verbose", "verbose");
    m_configLogLevelBox->addItem("debug", "debug");
    m_configLogLevelBox->addItem("info", "info");
    m_configLogLevelBox->addItem("warn", "warn");
    m_configLogLevelBox->addItem("error", "error");
    layout->addRow(tr("Log level"), m_configLogLevelBox);

    cardOuterLayout->addLayout(layout);
    cardOuterLayout->addWidget(makeHorizontalDivider(card));

    auto *buttons = new QHBoxLayout();
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    auto *openConfigButton = new QPushButton(tr("Open Config Directory"), card);
    auto *openKeymapButton = new QPushButton(tr("Open Keymap Directory"), card);
    auto *saveButton = new QPushButton(tr("Save"), card);
    saveButton->setProperty("btnRole", "primary");
    openConfigButton->setCursor(Qt::PointingHandCursor);
    openKeymapButton->setCursor(Qt::PointingHandCursor);
    saveButton->setCursor(Qt::PointingHandCursor);
    buttons->addWidget(openConfigButton);
    buttons->addWidget(openKeymapButton);
    buttons->addStretch(1);
    buttons->addWidget(saveButton);
    cardOuterLayout->addLayout(buttons);

    contentLayout->addWidget(card);
    contentLayout->addStretch();
    scrollArea->setWidget(content);
    pageLayout->addWidget(scrollArea);

    connect(openConfigButton, &QPushButton::clicked, this, [this] {
        openUserDirectory(Config::getInstance().getConfigDirectory());
    });
    connect(openKeymapButton, &QPushButton::clicked, this, [this] {
        openUserDirectory(getKeyMapPath());
    });
    connect(saveButton, &QPushButton::clicked, this, &Dialog::saveAdvancedConfig);
    loadAdvancedConfig();
}

void Dialog::loadAdvancedConfig()
{
    Config &config = Config::getInstance();
    if (m_configThemeBox) {
        m_configThemeBox->blockSignals(true);
        m_configThemeBox->setCurrentIndex(qMax(0, m_configThemeBox->findData(config.getTheme())));
        m_configThemeBox->blockSignals(false);
    }
    m_configLanguageBox->setCurrentIndex(qMax(0, m_configLanguageBox->findData(config.getLanguage())));
    m_configTitleEdit->setText(config.getTitle());
    m_configPushPathEdit->setText(config.getPushFilePath());
    m_configMaxFpsSpin->setValue(qBound(0, config.getMaxFps(), m_configMaxFpsSpin->maximum()));
    m_configRenderExpiredCheck->setChecked(config.getRenderExpiredFrames() != 0);
    m_configAutoDiscoverWirelessCheck->setChecked(config.getAutoDiscoverWireless());
    m_configOpenGlBox->setCurrentIndex(qMax(0, m_configOpenGlBox->findData(config.getDesktopOpenGL())));
    m_configServerPathEdit->setText(config.getServerPath());
    m_configAdbPathEdit->setText(config.getAdbPath());
    m_configCodecOptionsEdit->setText(config.getCodecOptions());
    m_configCodecNameEdit->setText(config.getCodecName());
    m_configLogLevelBox->setCurrentIndex(qMax(0, m_configLogLevelBox->findData(config.getLogLevel())));
}

void Dialog::saveAdvancedConfig()
{
    QString pushPath = m_configPushPathEdit->text().trimmed();
    if (!pushPath.isEmpty() && !pushPath.endsWith('/')) {
        pushPath += '/';
    }

    QMap<QString, QVariant> values;
    if (m_configThemeBox) {
        values.insert("Theme", m_configThemeBox->currentData());
    }
    values.insert("Language", m_configLanguageBox->currentData());
    values.insert("WindowTitle", m_configTitleEdit->text().trimmed());
    values.insert("PushFilePath", pushPath);
    values.insert("MaxFps", m_configMaxFpsSpin->value());
    values.insert("RenderExpiredFrames", m_configRenderExpiredCheck->isChecked() ? 1 : 0);
    values.insert("AutoDiscoverWireless", m_configAutoDiscoverWirelessCheck->isChecked() ? 1 : 0);
    values.insert("UseDesktopOpenGL", m_configOpenGlBox->currentData());
    values.insert("ServerPath", m_configServerPathEdit->text().trimmed());
    values.insert("AdbPath", m_configAdbPathEdit->text().trimmed());
    values.insert("CodecOptions", m_configCodecOptionsEdit->text().trimmed());
    values.insert("CodecName", m_configCodecNameEdit->text().trimmed());
    values.insert("LogLevel", m_configLogLevelBox->currentData());

    const bool wasAutoDiscoverEnabled = Config::getInstance().getAutoDiscoverWireless();
    if (!Config::getInstance().updateCommonConfig(values)) {
        StyledMessageBox::warning(this, tr("Save failed"), tr("Unable to save config.ini."));
        return;
    }
    if (m_configThemeBox) {
        ThemeManager::instance().applyTheme(m_configThemeBox->currentData().toString());
    }
    m_configPushPathEdit->setText(pushPath);
    if (m_configAutoDiscoverWirelessCheck->isChecked()) {
        if (!wasAutoDiscoverEnabled) {
            m_mdnsFailedEndpoints.clear();
            m_mdnsManualDisconnected.clear();
            discoverMdnsDevices();
        }
    } else {
        stopMdnsDiscovery();
    }
    StyledMessageBox::information(this, tr("Configuration saved"),
                                  tr("The settings were saved to config.ini. Restart QtScrcpy for all changes to take effect."));
}

void Dialog::openUserDirectory(const QString &path)
{
    if (!QDir().mkpath(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        StyledMessageBox::warning(this, tr("Open directory failed"), path);
    }
}

void Dialog::updateAdvancedDisplayUi()
{
    if (!m_displayModeBox) {
        return;
    }
    const bool existing = m_displayModeBox->currentIndex() == 1;
    const bool virtualDisplay = m_displayModeBox->currentIndex() == 2;
    m_displayIdEdit->setEnabled(existing);
    m_newDisplayEdit->setEnabled(virtualDisplay);
    m_flexDisplayCheck->setEnabled(virtualDisplay);
    if (!virtualDisplay) {
        m_flexDisplayCheck->setChecked(false);
    }
    m_displayImePolicyBox->setEnabled(virtualDisplay);
    m_vdSystemDecorationsCheck->setEnabled(virtualDisplay);
    m_vdDestroyContentCheck->setEnabled(virtualDisplay);
    m_cropEdit->setEnabled(!m_flexDisplayCheck->isChecked());
}

void Dialog::updateBootConfig(bool toView)
{
    if (toView) {
        UserBootConfig config = Config::getInstance().getUserBootConfig();

        if (config.bitRate == 0) {
            ui->bitRateBox->setCurrentText("Mbps");
        } else if (config.bitRate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(config.bitRate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(config.bitRate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }

        ui->maxSizeBox->setCurrentIndex(config.maxSizeIndex);
        ui->formatBox->setCurrentIndex(config.recordFormatIndex);
        ui->recordPathEdt->setText(config.recordPath);
        ui->lockOrientationBox->setCurrentIndex(config.lockOrientationIndex);
        ui->framelessCheck->setChecked(config.framelessWindow);
        ui->recordScreenCheck->setChecked(config.recordScreen);
        ui->notDisplayCheck->setChecked(config.recordBackground);
        ui->useReverseCheck->setChecked(config.reverseConnect);
        ui->fpsCheck->setChecked(config.showFPS);
        ui->alwaysTopCheck->setChecked(config.windowOnTop);
        ui->closeScreenCheck->setChecked(config.autoOffScreen);
        ui->stayAwakeCheck->setChecked(config.keepAlive);
        ui->useSingleModeCheck->setChecked(config.simpleMode);
        ui->autoUpdatecheckBox->setChecked(config.autoUpdateDevice);
        ui->showToolbar->setChecked(config.showToolbar);
        ui->quitOnCloseCheck->setChecked(config.quitOnClose);
        ui->decodeModeBox->setCurrentIndex(config.decodeMode);
        ui->codecModeBox->setCurrentIndex(config.codecModeIndex);

        // Restore encoder preset dialog state (if dialog was previously opened)
        if (m_presetDialog) {
            m_presetDialog->setLevel(config.presetLevel);
        }
        ui->videoSourceBox->setCurrentIndex(config.videoSource);
        ui->cameraFacingBox->setCurrentIndex(qBound(0, config.cameraFacing, 1));
        if (m_advancedDisplayGroup) {
            m_advancedDisplayGroup->setChecked(config.advancedDisplay);
            m_displayModeBox->setCurrentIndex(qBound(0, config.displayMode, 2));
            m_displayIdEdit->setText(config.displayId);
            m_newDisplayEdit->setText(config.newDisplay);
            m_cropEdit->setText(config.crop);
            m_flexDisplayCheck->setChecked(config.flexDisplay);
            m_displayImePolicyBox->setCurrentIndex(qMax(0, m_displayImePolicyBox->findData(config.displayImePolicy)));
            m_vdSystemDecorationsCheck->setChecked(config.vdSystemDecorations);
            m_vdDestroyContentCheck->setChecked(config.vdDestroyContent);
            m_keepActiveCheck->setChecked(config.keepActive);
            m_startAppBox->setEditText(config.startApp);
            updateAdvancedDisplayUi();
        }
        updateVideoSourceUi();
        updateRecordUiState();
    } else {
        UserBootConfig config = Config::getInstance().getUserBootConfig();

        config.bitRate = getBitRate();
        config.maxSizeIndex = ui->maxSizeBox->currentIndex();
        config.recordFormatIndex = ui->formatBox->currentIndex();
        config.recordPath = ui->recordPathEdt->text();
        config.lockOrientationIndex = ui->lockOrientationBox->currentIndex();
        config.recordScreen = ui->recordScreenCheck->isChecked();
        config.recordBackground = ui->notDisplayCheck->isChecked();
        config.reverseConnect = ui->useReverseCheck->isChecked();
        config.showFPS = ui->fpsCheck->isChecked();
        config.windowOnTop = ui->alwaysTopCheck->isChecked();
        config.autoOffScreen = ui->closeScreenCheck->isChecked();
        config.framelessWindow = ui->framelessCheck->isChecked();
        config.keepAlive = ui->stayAwakeCheck->isChecked();
        config.simpleMode = ui->useSingleModeCheck->isChecked();
        config.autoUpdateDevice = ui->autoUpdatecheckBox->isChecked();
        config.showToolbar = ui->showToolbar->isChecked();
        config.quitOnClose = ui->quitOnCloseCheck->isChecked();
        config.decodeMode = ui->decodeModeBox->currentIndex();
        config.codecModeIndex = ui->codecModeBox->currentIndex();

        // Save encoder preset dialog state (if opened)
        if (m_presetDialog) {
            config.presetLevel = m_presetDialog->selectedLevel();
        }

        config.videoSource = ui->videoSourceBox->currentIndex();
        config.cameraFacing = qMin(ui->cameraFacingBox->currentIndex(), 1);
        if (m_advancedDisplayGroup) {
            config.advancedDisplay = m_advancedDisplayGroup->isChecked();
            config.displayMode = m_displayModeBox->currentIndex();
            config.displayId = m_displayIdEdit->text().trimmed();
            config.newDisplay = m_newDisplayEdit->text().trimmed();
            config.crop = m_cropEdit->text().trimmed();
            config.flexDisplay = m_flexDisplayCheck->isChecked();
            config.displayImePolicy = m_displayImePolicyBox->currentData().toString();
            config.vdSystemDecorations = m_vdSystemDecorationsCheck->isChecked();
            config.vdDestroyContent = m_vdDestroyContentCheck->isChecked();
            config.keepActive = m_keepActiveCheck->isChecked();
            config.startApp = m_startAppBox->currentData().toString();
            if (config.startApp.isEmpty()) {
                config.startApp = m_startAppBox->currentText().trimmed();
            }
        }

        // 保存当前IP到历史记录
        QString currentIp = ui->deviceIpEdt->currentText().trimmed();
        if (!currentIp.isEmpty()) {
            saveIpHistory(currentIp);
        }

        Config::getInstance().setUserBootConfig(config);
    }
}

void Dialog::execAdbCmd()
{
    if (checkAdbRun()) {
        return;
    }
    QString cmd = ui->adbCommandEdt->text().trimmed();
    outLog("adb " + cmd, false);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    m_adb.execute(ui->serialBox->currentText().trimmed(), cmd.split(" ", Qt::SkipEmptyParts));
#else
    m_adb.execute(ui->serialBox->currentText().trimmed(), cmd.split(" ", QString::SkipEmptyParts));
#endif
}

void Dialog::delayMs(int ms)
{
    QTime dieTime = QTime::currentTime().addMSecs(ms);

    while (QTime::currentTime() < dieTime) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    }
}

QString Dialog::getGameScript(const QString &fileName)
{
    if (fileName.isEmpty()) {
        return "";
    }

    QFile loadFile(getKeyMapPath() + "/" + fileName);
    if (!loadFile.exists()) {
        loadFile.setFileName(getDefaultKeyMapPath() + "/" + fileName);
    }
    if (!loadFile.open(QIODevice::ReadOnly)) {
        outLog("open file failed:" + fileName, true);
        return "";
    }

    QString ret = loadFile.readAll();
    loadFile.close();
    return ret;
}

void Dialog::slotActivated(QSystemTrayIcon::ActivationReason reason)
{
    switch (reason) {
    case QSystemTrayIcon::Trigger:
#ifdef Q_OS_WIN32
        this->show();
#endif
        break;
    default:
        break;
    }
}

void Dialog::bringToFront()
{
    show();
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();
}

void Dialog::closeEvent(QCloseEvent *event)
{
    if (ui->quitOnCloseCheck->isChecked()) {
        // The user opted out of the system tray: closing the window quits the app.
        // Ignore the event (instead of accepting it) so WA_DeleteOnClose does not
        // delete this dialog here; main() deletes it after the event loop returns.
        m_hideIcon->hide();
        event->ignore();
        qApp->quit();
        return;
    }

    this->hide();
    if (!Config::getInstance().getTrayMessageShown()) {
        Config::getInstance().setTrayMessageShown(true);
        m_hideIcon->showMessage(tr("Notice"),
                                tr("Hidden here!"),
                                QSystemTrayIcon::Information,
                                3000);
    }
    event->ignore();
}

void Dialog::on_updateDevice_clicked()
{
    const QObject *src = sender();
    if (src == ui->updateDevice || src == m_deviceHeaderRefreshBtn || src == m_deviceListPanel) {
        m_mdnsFailedEndpoints.clear();
        m_mdnsManualDisconnected.clear();
    }
    if (checkAdbRun()) {
        return;
    }
    outLog("update devices...", false);
    m_adb.execute("", QStringList() << "devices");
}

void Dialog::discoverMdnsDevices()
{
    if (!Config::getInstance().getAutoDiscoverWireless()) {
        return;
    }
    if (m_mdnsAdb.isRuning() || !m_pendingMdnsEndpoints.isEmpty()) {
        return;
    }
    m_mdnsTimeoutTimer.start(8000);
    m_mdnsAdb.execute("", QStringList() << "mdns" << "services");
}

void Dialog::connectNextMdnsEndpoint()
{
    if (!Config::getInstance().getAutoDiscoverWireless()) {
        stopMdnsDiscovery();
        return;
    }
    if (m_mdnsAdb.isRuning() || m_pendingMdnsEndpoints.isEmpty()) {
        return;
    }
    m_currentMdnsEndpoint = m_pendingMdnsEndpoints.takeFirst();
    m_mdnsTimeoutTimer.start(8000);
    m_mdnsAdb.execute("", QStringList() << "connect" << m_currentMdnsEndpoint);
}

void Dialog::stopMdnsDiscovery()
{
    m_mdnsTimeoutTimer.stop();
    m_pendingMdnsEndpoints.clear();
    m_currentMdnsEndpoint.clear();
    m_mdnsConnectedAny = false;
    if (m_mdnsAdb.isRuning()) {
        m_mdnsAdb.kill();
    }
}

void Dialog::scheduleDevicesRefreshAfterMdns()
{
    QTimer::singleShot(0, this, [this]() {
        if (!m_adb.isRuning()) {
            m_skipNextMdnsDiscovery = true;
            m_adb.execute("", QStringList() << "devices");
        } else {
            m_pendingDevicesRefreshAfterMdns = true;
        }
    });
}

void Dialog::updateVideoSourceUi()
{
    const bool camera = ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA;
    ui->cameraFacingLabel->setEnabled(camera);
    ui->cameraFacingBox->setEnabled(camera);
    ui->refreshCameraBtn->setEnabled(camera);
    ui->closeScreenCheck->setEnabled(!camera);
    ui->stayAwakeCheck->setEnabled(!camera);
    ui->gameBox->setEnabled(!camera);
    ui->refreshGameScriptBtn->setEnabled(!camera);
    ui->applyScriptBtn->setEnabled(!camera);
    ui->installSndcpyBtn->setEnabled(!camera);
    ui->startAudioBtn->setEnabled(!camera);
    if (m_advancedDisplayGroup) {
        m_advancedDisplayGroup->setEnabled(!camera);
    }
    updateDeviceControlsEnabled();
}

void Dialog::on_videoSourceBox_currentIndexChanged(int)
{
    updateVideoSourceUi();
}

void Dialog::on_startServerBtn_clicked()
{
    outLog("start server...", false);

    // this is ok that "original" toUshort is 0
    quint16 videoSize = ui->maxSizeBox->currentText().trimmed().toUShort();
    qsc::DeviceParams params;
    params.serial = ui->serialBox->currentText().trimmed();
    params.maxSize = videoSize;
    params.bitRate = getBitRate();
    // on devices with Android >= 10, the capture frame rate can be limited
    params.maxFps = static_cast<quint32>(Config::getInstance().getMaxFps());
    params.videoSource = static_cast<qsc::VideoSource>(ui->videoSourceBox->currentIndex());
    params.cameraFacing = ui->cameraFacingBox->currentIndex() == 1
            ? qsc::CAMERA_FACING_FRONT
            : qsc::CAMERA_FACING_BACK;
    params.cameraId = ui->cameraFacingBox->currentData().toString();
    const bool camera = params.videoSource == qsc::VIDEO_SOURCE_CAMERA;
    params.closeScreen = !camera && ui->closeScreenCheck->isChecked();
    params.useReverse = ui->useReverseCheck->isChecked();
    params.display = !ui->notDisplayCheck->isChecked();
    params.renderExpiredFrames = Config::getInstance().getRenderExpiredFrames();
    if (ui->lockOrientationBox->currentIndex() > 0) {
        params.captureOrientationLock = 1;
        params.captureOrientation = (ui->lockOrientationBox->currentIndex() - 1) * 90;
    }
    // Camera sensors expose their video stream in landscape by default. Rotate
    // the default camera preview to portrait, while preserving an explicit
    // orientation selected by the user.
    if (camera && params.captureOrientationLock == 0) {
        params.captureOrientation = 90;
    }
    params.stayAwake = !camera && ui->stayAwakeCheck->isChecked();
    params.recordFile = ui->recordScreenCheck->isChecked();
    params.recordPath = ui->recordPathEdt->text().trimmed();
    params.recordFileFormat = ui->formatBox->currentText().trimmed();
    params.serverLocalPath = getServerPath();
    params.serverRemotePath = Config::getInstance().getServerPath();
    params.pushFilePath = Config::getInstance().getPushFilePath();
    params.gameScript = camera ? QString() : getGameScript(ui->gameBox->currentText());
    params.logLevel = Config::getInstance().getLogLevel();
    // Apply an encoder preset (when a preset mode is selected) or the ini default.
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex > 0) {
        const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);
        // Restore from the open dialog's selection, or fall back to the saved tier.
        int level = 1;
        if (m_presetDialog) {
            level = m_presetDialog->selectedLevel();
        } else {
            level = Config::getInstance().getUserBootConfig().presetLevel;
        }
        QString codecOptions;
        quint32 bitRate = 0;
        preset.buildParams(level, codecOptions, bitRate);
        params.codecOptions = codecOptions;
        if (!preset.codecName.isEmpty()) {
            params.codecName = preset.codecName;
        }
        if (bitRate > 0) {
            params.bitRate = bitRate;
        }
    } else {
        params.codecOptions = Config::getInstance().getCodecOptions();
        params.codecName = Config::getInstance().getCodecName();
    }
    params.scid = QRandomGenerator::global()->bounded(1, 10000) & 0x7FFFFFFF;
    params.decodeMode = ui->decodeModeBox->currentIndex();
    // Disabled widgets may remain checked from persisted settings. Advanced
    // display options are not valid for camera capture, so never copy them
    // into camera session parameters.
    if (!camera && m_advancedDisplayGroup && m_advancedDisplayGroup->isChecked()) {
        const int displayMode = m_displayModeBox->currentIndex();
        if (displayMode == 1) {
            bool ok = false;
            const int displayId = m_displayIdEdit->text().trimmed().toInt(&ok);
            if (!ok || displayId < 0) {
                outLog(tr("invalid display ID"));
                return;
            }
            params.displayId = displayId;
        } else if (displayMode == 2) {
            params.newDisplay = m_newDisplayEdit->text().trimmed();
            if (params.newDisplay.isEmpty()) {
                // Match scrcpy's flex default (1280x960 at 160 dpi) while
                // keeping the command-line parameter explicit.
                params.newDisplay = "1280x960/160";
            }
            params.flexDisplay = m_flexDisplayCheck->isChecked();
            params.vdSystemDecorations = m_vdSystemDecorationsCheck->isChecked();
            params.vdDestroyContent = m_vdDestroyContentCheck->isChecked();
            params.displayImePolicy = m_displayImePolicyBox->currentData().toString();
        }
        params.keepActive = m_keepActiveCheck->isChecked();
        params.startApp = m_startAppBox->currentData().toString();
        if (params.startApp.isEmpty()) {
            params.startApp = m_startAppBox->currentText().trimmed();
        }
        // scrcpy forbids crop with flex display. Preserve the entered value
        // for a later non-flex session, but never pass it to the server.
        params.crop = params.flexDisplay ? QString() : m_cropEdit->text().trimmed();
    }
    if (params.flexDisplay && (params.newDisplay.isEmpty() || !params.display || !params.crop.isEmpty())) {
        outLog(tr("flex display requires video, a new virtual display, and no crop"));
        return;
    }

    const bool needsVirtualDisplayCheck = !params.newDisplay.isEmpty();
    if (!camera && !needsVirtualDisplayCheck) {
        qsc::IDeviceManage::getInstance().connectDevice(params);
        return;
    }

    auto *versionAdb = new qsc::AdbProcess(this);
    connect(versionAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, versionAdb, camera, params](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            bool ok = false;
            const int sdk = versionAdb->getStdOut().trimmed().toInt(&ok);
            const int minimumSdk = camera ? 31 : 29;
            if (ok && sdk >= minimumSdk) {
                qsc::IDeviceManage::getInstance().connectDevice(params);
            } else {
                outLog(camera ? tr("camera preview requires Android 12 or later")
                              : tr("virtual display requires Android 10 or later"));
            }
            versionAdb->deleteLater();
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            outLog(tr("could not verify Android version for camera preview"));
            versionAdb->deleteLater();
        }
    });
    versionAdb->execute(params.serial, QStringList() << "shell" << "getprop" << "ro.build.version.sdk");
}

void Dialog::on_refreshCameraBtn_clicked()
{
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        outLog(tr("no device"));
        return;
    }
    if (qsc::IDeviceManage::getInstance().getDevice(serial)) {
        outLog(tr("stop preview first"));
        return;
    }

    ui->refreshCameraBtn->setEnabled(false);
    ui->refreshCameraBtn->setText("...");

    auto *pushAdb = new qsc::AdbProcess(this);
    connect(pushAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, pushAdb, serial](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            pushAdb->deleteLater();

            auto *listAdb = new qsc::AdbProcess(this);
            connect(listAdb, &qsc::AdbProcess::adbProcessResult, this,
                    [this, listAdb](qsc::AdbProcess::ADB_EXEC_RESULT listResult) {
                if (listResult == qsc::AdbProcess::AER_SUCCESS_START) {
                    return;
                }
                ui->refreshCameraBtn->setText(tr("refresh"));
                ui->refreshCameraBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA);

                if (listResult != qsc::AdbProcess::AER_SUCCESS_EXEC) {
                    outLog(tr("camera refresh failed"));
                    listAdb->deleteLater();
                    return;
                }

                const QString output = listAdb->getStdOut() + '\n' + listAdb->getErrorOut();
                const QRegularExpression pattern(R"(--camera-id=(\S+)\s+\(([^,\)]+))");
                QRegularExpressionMatchIterator matches = pattern.globalMatch(output);

                const int facingIndex = ui->cameraFacingBox->currentIndex();
                ui->cameraFacingBox->clear();
                ui->cameraFacingBox->addItem(tr("back"));
                ui->cameraFacingBox->addItem(tr("front"));

                int cameraCount = 0;
                while (matches.hasNext()) {
                    const QRegularExpressionMatch match = matches.next();
                    const QString cameraId = match.captured(1);
                    const QString facing = match.captured(2).trimmed();
                    ui->cameraFacingBox->addItem(QString("%1 (%2)").arg(cameraId, facing), cameraId);
                    ++cameraCount;
                }

                ui->cameraFacingBox->setCurrentIndex(qMin(facingIndex, ui->cameraFacingBox->count() - 1));
                outLog(cameraCount ? tr("camera refreshed") : tr("no camera"));
                listAdb->deleteLater();
            });

            QStringList args;
            args << "shell";
            args << QString("CLASSPATH=%1").arg(Config::getInstance().getServerPath());
            args << "app_process" << "/" << "com.genymobile.scrcpy.Server" << "4.1";
            args << "list_cameras=true" << "log_level=info";
            listAdb->execute(serial, args);
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            ui->refreshCameraBtn->setText(tr("refresh"));
            ui->refreshCameraBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA);
            outLog(tr("camera refresh failed"));
            pushAdb->deleteLater();
        }
    });
    pushAdb->push(serial, getServerPath(), Config::getInstance().getServerPath());
}

void Dialog::refreshApps()
{
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        outLog(tr("no device"));
        return;
    }
    if (qsc::IDeviceManage::getInstance().getDevice(serial)) {
        outLog(tr("stop server first"));
        return;
    }

    m_refreshAppsBtn->setEnabled(false);
    m_refreshAppsBtn->setText("...");

    auto restoreRefreshButton = [this]() {
        m_refreshAppsBtn->setText(tr("refresh"));
        m_refreshAppsBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_DISPLAY);
    };

    auto *pushAdb = new qsc::AdbProcess(this);
    connect(pushAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, pushAdb, serial, restoreRefreshButton](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            pushAdb->deleteLater();

            auto *listAdb = new qsc::AdbProcess(this);
            connect(listAdb, &qsc::AdbProcess::adbProcessResult, this,
                    [this, listAdb, restoreRefreshButton](qsc::AdbProcess::ADB_EXEC_RESULT listResult) {
                if (listResult == qsc::AdbProcess::AER_SUCCESS_START) {
                    return;
                }
                restoreRefreshButton();

                if (listResult != qsc::AdbProcess::AER_SUCCESS_EXEC) {
                    outLog(tr("app refresh failed"));
                    listAdb->deleteLater();
                    return;
                }

                const QString selected = m_startAppBox->currentData().toString().isEmpty()
                        ? m_startAppBox->currentText().trimmed()
                        : m_startAppBox->currentData().toString();
                const QString output = listAdb->getStdOut() + '\n' + listAdb->getErrorOut();
                const QRegularExpression pattern(
                        R"(^\s*[\*\-]\s+(.+?)\s+([A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)+)\s*$)",
                        QRegularExpression::MultilineOption);
                QRegularExpressionMatchIterator matches = pattern.globalMatch(output);

                m_startAppBox->clear();
                m_startAppBox->addItem(QString(), QString());
                int appCount = 0;
                while (matches.hasNext()) {
                    const QRegularExpressionMatch match = matches.next();
                    const QString name = match.captured(1).trimmed();
                    const QString packageName = match.captured(2);
                    m_startAppBox->addItem(QString("%1 (%2)").arg(name, packageName), packageName);
                    ++appCount;
                }

                const int selectedIndex = m_startAppBox->findData(selected);
                if (selectedIndex >= 0) {
                    m_startAppBox->setCurrentIndex(selectedIndex);
                } else {
                    m_startAppBox->setEditText(selected);
                }
                outLog(appCount ? tr("apps refreshed") : tr("no launchable app"));
                listAdb->deleteLater();
            });

            QStringList args;
            args << "shell";
            args << QString("CLASSPATH=%1").arg(Config::getInstance().getServerPath());
            args << "app_process" << "/" << "com.genymobile.scrcpy.Server" << "4.1";
            args << "list_apps=true" << "log_level=info";
            listAdb->execute(serial, args);
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            restoreRefreshButton();
            outLog(tr("app refresh failed"));
            pushAdb->deleteLater();
        }
    });
    pushAdb->push(serial, getServerPath(), Config::getInstance().getServerPath());
}

void Dialog::on_stopServerBtn_clicked()
{
    if (qsc::IDeviceManage::getInstance().disconnectDevice(ui->serialBox->currentText().trimmed())) {
        outLog("stop server");
    }
}

void Dialog::on_wirelessConnectBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }
    QString addr = ui->deviceIpEdt->currentText().trimmed();
    if (addr.isEmpty()) {
        outLog("error: device ip is null", false);
        return;
    }

    if (!ui->devicePortEdt->currentText().isEmpty()) {
        addr += ":";
        addr += ui->devicePortEdt->currentText().trimmed();
    } else if (!ui->devicePortEdt->lineEdit()->placeholderText().isEmpty()) {
        addr += ":";
        addr += ui->devicePortEdt->lineEdit()->placeholderText().trimmed();
    } else {
        outLog("error: device port is null", false);
        return;
    }

    // 保存IP历史记录 - 只保存IP部分,不包含端口
    QString ip = addr.split(":").first();
    if (!ip.isEmpty()) {
        saveIpHistory(ip);
    }
    
    // 保存端口历史记录
    QString port = addr.split(":").last();
    if (!port.isEmpty() && port != ip) {
        savePortHistory(port);
    }

    m_mdnsManualDisconnected.remove(addr);
    m_mdnsFailedEndpoints.remove(addr);
    outLog("wireless connect...", false);
    QStringList adbArgs;
    adbArgs << "connect";
    adbArgs << addr;
    m_adb.execute("", adbArgs);
}

void Dialog::on_startAdbdBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }
    outLog("start devices adbd...", false);
    // adb tcpip 5555
    QStringList adbArgs;
    adbArgs << "tcpip";
    adbArgs << "5555";
    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::outLog(const QString &log, bool newLine)
{
    // avoid sub thread update ui
    QString backLog = log;
    QTimer::singleShot(0, this, [this, backLog, newLine]() {
        ui->outEdit->append(backLog);
        if (newLine) {
            ui->outEdit->append("<br/>");
        }
    });
}

bool Dialog::filterLog(const QString &log)
{
    if (log.contains("app_proces")) {
        return true;
    }
    if (log.contains("Unable to set geometry")) {
        return true;
    }
    return false;
}

bool Dialog::checkAdbRun()
{
    if (m_adb.isRuning()) {
        outLog("wait for the end of the current command to run");
    }
    return m_adb.isRuning();
}

void Dialog::on_getIPBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }

    outLog("get ip...", false);
    // adb -s P7C0218510000537 shell ifconfig wlan0
    // or
    // adb -s P7C0218510000537 shell ip -f inet addr show wlan0
    QStringList adbArgs;
#if 0
    adbArgs << "shell";
    adbArgs << "ip";
    adbArgs << "-f";
    adbArgs << "inet";
    adbArgs << "addr";
    adbArgs << "show";
    adbArgs << "wlan0";
#else
    adbArgs << "shell";
    adbArgs << "ifconfig";
    adbArgs << "wlan0";
#endif
    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::getIPbyIp()
{
    if (checkAdbRun()) {
        return;
    }

    QStringList adbArgs;
    adbArgs << "shell";
    adbArgs << "ip -o a";

    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::onDeviceConnected(bool success, const QString &serial, const QString &deviceName, const QSize &size)
{
    Q_UNUSED(deviceName);
    if (!success) {
        return;
    }
    auto videoForm = new VideoForm(ui->framelessCheck->isChecked(), Config::getInstance().getSkin(), ui->showToolbar->isChecked(), ui->decodeModeBox->currentIndex());
    videoForm->setSerial(serial);

    qsc::IDeviceManage::getInstance().getDevice(serial)->setUserData(static_cast<void*>(videoForm));
    qsc::IDeviceManage::getInstance().getDevice(serial)->registerDeviceObserver(videoForm);


    videoForm->showFPS(ui->fpsCheck->isChecked());

    if (ui->alwaysTopCheck->isChecked()) {
        videoForm->staysOnTop();
    }

#ifndef Q_OS_WIN32
    // must be show before updateShowSize
    videoForm->show();
#endif
    QString name = Config::getInstance().getNickName(serial);
    if (name.isEmpty()) {
        name = Config::getInstance().getTitle();
    }
    videoForm->setWindowTitle(name + "-" + serial);
    videoForm->updateShowSize(size);

    bool deviceVer = size.height() > size.width();
    QRect rc = Config::getInstance().getRect(serial);
    bool rcVer = rc.height() > rc.width();
    // same width/height rate
    if (rc.isValid() && (deviceVer == rcVer)) {
        // mark: resize is for fix setGeometry magneticwidget bug
        videoForm->resize(rc.size());
        videoForm->setGeometry(rc);
    }

#ifdef Q_OS_WIN32
    // windows是show太早可以看到resize的过程
    QTimer::singleShot(200, videoForm, [videoForm](){videoForm->show();});
#endif

    GroupController::instance().addDevice(serial);

    detachFpsObserver(serial);
    if (auto device = qsc::IDeviceManage::getInstance().getDevice(serial)) {
        auto *observer = new DeviceFpsObserver(this, serial);
        device->registerDeviceObserver(observer);
        m_fpsObservers.insert(serial, observer);
    }
    m_mirroringSerials.insert(serial);
    m_mirroringFps.insert(serial, 0);
    if (m_deviceListPanel) {
        m_deviceListPanel->setDeviceMirrorState(serial, true, 0);
    }
    updateDeviceControlsEnabled();
}

void Dialog::onDeviceDisconnected(QString serial)
{
    detachFpsObserver(serial);
    m_mirroringSerials.remove(serial);
    m_mirroringFps.remove(serial);
    if (m_deviceListPanel) {
        m_deviceListPanel->setDeviceMirrorState(serial, false, 0);
    }
    updateDeviceControlsEnabled();

    GroupController::instance().removeDevice(serial);
    auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
    if (!device) {
        return;
    }
    auto data = device->getUserData();
    if (data) {
        VideoForm* vf = static_cast<VideoForm*>(data);
        qsc::IDeviceManage::getInstance().getDevice(serial)->deRegisterDeviceObserver(vf);
        vf->close();
        vf->deleteLater();
    }
}

void Dialog::on_wirelessDisConnectBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }

    auto isWirelessSerial = [](const QString &s) -> bool {
        if (s.endsWith(QStringLiteral("._adb-tls-connect._tcp"))
            || s.endsWith(QStringLiteral("._adb-tls-connect._tcp."))) {
            return true;
        }
        const auto colonIdx = s.lastIndexOf(QLatin1Char(':'));
        if (colonIdx <= 0) {
            return false;
        }
        if (s.startsWith(QLatin1Char('['))) {
            const auto closeBracketIdx = s.indexOf(QLatin1Char(']'));
            if (closeBracketIdx <= 1 || colonIdx != closeBracketIdx + 1) {
                return false;
            }
        } else if (s.indexOf(QLatin1Char(':')) != colonIdx) {
            return false;
        }
        bool portOk = false;
        const uint port = s.mid(colonIdx + 1).toUInt(&portOk);
        return portOk && port >= 1u && port <= 65535u;
    };

    auto hasExplicitPort = [](const QString &s) -> bool {
        if (s.endsWith(QStringLiteral("._adb-tls-connect._tcp"))
            || s.endsWith(QStringLiteral("._adb-tls-connect._tcp."))) {
            return true;
        }
        if (s.startsWith(QLatin1Char('['))) {
            return s.contains(QStringLiteral("]:"));
        }
        return s.count(QLatin1Char(':')) == 1;
    };

    const QString addr = ui->deviceIpEdt->currentText().trimmed();
    QString target;
    if (addr.isEmpty()) {
        const QString selectedSerial = ui->serialBox->currentText().trimmed();
        if (!selectedSerial.isEmpty() && isWirelessSerial(selectedSerial)) {
            target = selectedSerial;
        } else {
            target.clear();
        }
    } else if (hasExplicitPort(addr) || addr.count(QLatin1Char(':')) > 1) {
        target = addr;
    } else {
        const QString port = ui->devicePortEdt->currentText().trimmed();
        const QString hostPort = port.isEmpty() ? QString() : (addr + QStringLiteral(":") + port);
        if (!hostPort.isEmpty() && m_adbKnownSerials.contains(hostPort)) {
            target = hostPort;
        } else {
            const QString hostPrefix = addr + QStringLiteral(":");
            QString matchedSerial;
            int matchCount = 0;
            for (const QString &serial : m_adbKnownSerials) {
                if (serial.startsWith(hostPrefix)) {
                    matchedSerial = serial;
                    ++matchCount;
                }
            }
            if (matchCount == 1) {
                target = matchedSerial;
            } else {
                target = hostPort.isEmpty() ? addr : hostPort;
            }
        }
    }

    auto matchesTarget = [&target, &isWirelessSerial, &hasExplicitPort](const QString &candidate) -> bool {
        if (target.isEmpty()) {
            return isWirelessSerial(candidate);
        }
        return candidate == target
            || (!hasExplicitPort(target) && candidate.startsWith(target + QStringLiteral(":")));
    };

    if (!target.isEmpty() && isWirelessSerial(target)) {
        m_mdnsManualDisconnected.insert(target);
    }
    for (const QString &serial : m_adbKnownSerials) {
        if (matchesTarget(serial)) {
            m_mdnsManualDisconnected.insert(serial);
        }
    }
    for (int i = m_pendingMdnsEndpoints.size() - 1; i >= 0; --i) {
        const QString endpoint = m_pendingMdnsEndpoints.at(i);
        if (matchesTarget(endpoint)) {
            m_mdnsManualDisconnected.insert(endpoint);
            m_pendingMdnsEndpoints.removeAt(i);
        }
    }
    if (!m_currentMdnsEndpoint.isEmpty() && matchesTarget(m_currentMdnsEndpoint)) {
        m_mdnsManualDisconnected.insert(m_currentMdnsEndpoint);
    }
    outLog("wireless disconnect...", false);
    QStringList adbArgs;
    adbArgs << "disconnect";
    if (!target.isEmpty()) {
        adbArgs << target;
    }
    m_adb.execute("", adbArgs);
}

void Dialog::on_selectRecordPathBtn_clicked()
{
    QFileDialog::Options options = QFileDialog::DontResolveSymlinks | QFileDialog::ShowDirsOnly;
    QString directory = QFileDialog::getExistingDirectory(this, tr("select path"), "", options);
    ui->recordPathEdt->setText(directory);
}

void Dialog::on_recordPathEdt_textChanged(const QString &arg1)
{
    ui->recordPathEdt->setToolTip(arg1.trimmed());
    updateRecordUiState();
}

void Dialog::on_adbCommandBtn_clicked()
{
    execAdbCmd();
}

void Dialog::on_stopAdbBtn_clicked()
{
    m_adb.kill();
    stopMdnsDiscovery();
}

void Dialog::on_clearOut_clicked()
{
    ui->outEdit->clear();
}

void Dialog::on_stopAllServerBtn_clicked()
{
    qsc::IDeviceManage::getInstance().disconnectAllDevice();
}

void Dialog::on_refreshGameScriptBtn_clicked()
{
    ui->gameBox->clear();
    initializeKeyMapDirectory();
    const QDir userDir(getKeyMapPath());
    const QDir defaultDir(getDefaultKeyMapPath());
    if (!userDir.exists() && !defaultDir.exists()) {
        outLog("keymap directory not find", true);
        return;
    }
    QSet<QString> fileNames;
    const QList<QDir> directories {userDir, defaultDir};
    for (const QDir &dir : directories) {
        const QFileInfoList list = dir.entryInfoList(QStringList() << "*.json", QDir::Files | QDir::NoSymLinks);
        for (const QFileInfo &fileInfo : list) {
            if (!fileNames.contains(fileInfo.fileName())) {
                fileNames.insert(fileInfo.fileName());
                ui->gameBox->addItem(fileInfo.fileName());
            }
        }
    }
}

void Dialog::on_applyScriptBtn_clicked()
{
    auto curSerial = ui->serialBox->currentText().trimmed();
    auto device = qsc::IDeviceManage::getInstance().getDevice(curSerial);
    if (!device) {
        return;
    }

    device->updateScript(getGameScript(ui->gameBox->currentText()));
}

void Dialog::on_recordScreenCheck_clicked(bool checked)
{
    if (checked) {
        QString fileDir(ui->recordPathEdt->text().trimmed());
        if (fileDir.isEmpty()) {
            qWarning() << "please select record save path!!!";
            ui->recordScreenCheck->setChecked(false);
        }
    }
    updateRecordUiState();
}

void Dialog::on_usbConnectBtn_clicked()
{
    on_stopAllServerBtn_clicked();
    delayMs(200);
    on_updateDevice_clicked();
    delayMs(200);

    int firstUsbDevice = findDeviceFromeSerialBox(false);
    if (-1 == firstUsbDevice) {
        qWarning() << "No use device is found!";
        return;
    }
    ui->serialBox->setCurrentIndex(firstUsbDevice);

    on_startServerBtn_clicked();
}

int Dialog::findDeviceFromeSerialBox(bool wifi)
{
    QString regStr = "\\b(?:(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\\.){3}(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\\:([0-9]|[1-9]\\d|[1-9]\\d{2}|[1-9]\\d{3}|[1-5]\\d{4}|6[0-4]\\d{3}|65[0-4]\\d{2}|655[0-2]\\d|6553[0-5])\\b";
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    QRegExp regIP(regStr);
#else
    QRegularExpression regIP(regStr);
#endif
    for (int i = 0; i < ui->serialBox->count(); ++i) {
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        bool isWifi = regIP.exactMatch(ui->serialBox->itemText(i));
#else
        bool isWifi = regIP.match(ui->serialBox->itemText(i)).hasMatch();
#endif
        bool found = wifi ? isWifi : !isWifi;
        if (found) {
            return i;
        }
    }

    return -1;
}

void Dialog::on_wifiConnectBtn_clicked()
{
    on_stopAllServerBtn_clicked();
    delayMs(200);

    on_updateDevice_clicked();
    delayMs(200);

    int firstUsbDevice = findDeviceFromeSerialBox(false);
    if (-1 == firstUsbDevice) {
        qWarning() << "No use device is found!";
        return;
    }
    ui->serialBox->setCurrentIndex(firstUsbDevice);

    on_getIPBtn_clicked();
    delayMs(200);

    on_startAdbdBtn_clicked();
    delayMs(1000);

    on_wirelessConnectBtn_clicked();
    delayMs(2000);

    on_updateDevice_clicked();
    delayMs(200);

    int firstWifiDevice = findDeviceFromeSerialBox(true);
    if (-1 == firstWifiDevice) {
        qWarning() << "No wifi device is found!";
        return;
    }
    ui->serialBox->setCurrentIndex(firstWifiDevice);

    on_startServerBtn_clicked();
}

void Dialog::on_connectedPhoneList_itemDoubleClicked(QListWidgetItem *item)
{
    Q_UNUSED(item);
    ui->serialBox->setCurrentIndex(ui->connectedPhoneList->currentRow());
    on_startServerBtn_clicked();
}

void Dialog::on_updateNameBtn_clicked()
{
    if (ui->serialBox->count() != 0) {
        const QString serial = ui->serialBox->currentText().trimmed();
        const QString nickName = ui->userNameEdt->text().isEmpty()
            ? QStringLiteral("Phone")
            : ui->userNameEdt->text();
        Config::getInstance().setNickName(serial, nickName);
        if (m_deviceListPanel) {
            m_deviceListPanel->setDeviceNickName(serial, nickName);
        }

        on_updateDevice_clicked();

        qDebug() << "Update OK!";
    } else {
        qWarning() << "No device is connected!";
    }
}

void Dialog::on_useSingleModeCheck_clicked()
{
    const bool simple = ui->useSingleModeCheck->isChecked();
    if (simple) {
        if (ui->rightWidget->isVisible() && width() >= 700) {
            m_lastFullWidth = width();
        }
        ui->rightWidget->hide();
        ui->leftWidget->setMinimumWidth(352);
        ui->leftWidget->setMaximumWidth(QWIDGETSIZE_MAX);
        setMinimumWidth(372);
        const int targetH = qMax(height(), 680);
        if (layout()) {
            layout()->activate();
        }
        adjustSize();
        resize(372, targetH);
    } else {
        ui->leftWidget->setFixedWidth(348);
        ui->rightWidget->show();
        setMinimumWidth(900);
        const int targetW = qMax(m_lastFullWidth, 1020);
        const int targetH = qMax(height(), 680);
        if (layout()) {
            layout()->activate();
        }
        resize(targetW, targetH);
        if (!m_adbCollapsed && !m_adbMaximized) {
            QTimer::singleShot(0, this, [this]() { applyInitialAdbSplitSizes(); });
        }
    }

    updateSimpleModeButton();
    if (m_topVersionBadge) {
        m_topVersionBadge->setVisible(!simple);
    }
    if (m_topStatusBadge && WindowChrome::supportsUnifiedTitleBar()) {
        m_topStatusBadge->setVisible(!simple);
    }

    // Qt5 Cocoa 在 setMinimumWidth / resize / adjustSize 期间可能通过 propagateSizeHints
    // 冲掉 NSWindowStyleMaskFullSizeContentView，这里同步 + 下一事件循环双保险恢复。
    if (WindowChrome::supportsUnifiedTitleBar()) {
        WindowChrome::applyWindowChrome(this, ThemeManager::instance().isDark(), true);
        QTimer::singleShot(0, this, [this]() {
            WindowChrome::applyWindowChrome(this, ThemeManager::instance().isDark(), true);
        });
    }
}

void Dialog::on_serialBox_currentIndexChanged(const QString &arg1)
{
    const QString serial = arg1.trimmed();
    ui->userNameEdt->setText(serial.isEmpty() ? QString() : Config::getInstance().getNickName(serial));

    QString ip;
    QString port;
    if (parseWirelessEndpoint(serial, ip, port)) {
        ui->deviceIpEdt->setEditText(ip);
        ui->devicePortEdt->setEditText(port);
    }

    if (m_deviceListPanel && !serial.isEmpty()) {
        m_deviceListPanel->selectSerial(serial);
    }
    updateDeviceControlsEnabled();
}

quint32 Dialog::getBitRate()
{
    return ui->bitRateEdit->text().trimmed().toUInt() *
            (ui->bitRateBox->currentText() == QString("Mbps") ? 1000000 : 1000);
}

const QString &Dialog::getServerPath()
{
    static QString serverPath;
    if (serverPath.isEmpty()) {
        serverPath = QString::fromLocal8Bit(qgetenv("QTSCRCPY_SERVER_PATH"));
        QFileInfo fileInfo(serverPath);
        if (serverPath.isEmpty() || !fileInfo.isFile()) {
            serverPath = QCoreApplication::applicationDirPath() + "/scrcpy-server";
        }
    }
    return serverPath;
}

void Dialog::on_startAudioBtn_clicked()
{
    if (ui->serialBox->count() == 0) {
        qWarning() << "No device is connected!";
        return;
    }

    m_audioOutput.start(ui->serialBox->currentText(), 28200);
}

void Dialog::on_stopAudioBtn_clicked()
{
    m_audioOutput.stop();
}

void Dialog::on_installSndcpyBtn_clicked()
{
    if (ui->serialBox->count() == 0) {
        qWarning() << "No device is connected!";
        return;
    }
    m_audioOutput.installonly(ui->serialBox->currentText(), 28200);
}

void Dialog::on_autoUpdatecheckBox_toggled(bool checked)
{
    if (checked) {
        m_autoUpdatetimer.start(5000);
    } else {
        m_autoUpdatetimer.stop();
    }
}

void Dialog::loadIpHistory()
{
    QStringList ipList = Config::getInstance().getIpHistory();
    ui->deviceIpEdt->clear();
    ui->deviceIpEdt->addItems(ipList);

    if (ui->deviceIpEdt->lineEdit()) {
        ui->deviceIpEdt->lineEdit()->setFrame(false);
        ui->deviceIpEdt->lineEdit()->setTextMargins(0, 0, 0, 0);
        ui->deviceIpEdt->lineEdit()->setMaxLength(128);
        ui->deviceIpEdt->lineEdit()->setPlaceholderText("192.168.0.1");
    }
    updateWirelessHistoryMenu();
}

void Dialog::saveIpHistory(const QString &ip)
{
    if (ip.isEmpty()) {
        return;
    }
    
    Config::getInstance().saveIpHistory(ip);
    
    // 更新ComboBox
    loadIpHistory();
    ui->deviceIpEdt->setCurrentText(ip);
}

void Dialog::showIpEditMenu(const QPoint &pos)
{
    QMenu *menu = ui->deviceIpEdt->lineEdit()->createStandardContextMenu();
    menu->addSeparator();
    
    QAction *clearHistoryAction = new QAction(tr("Clear History"), menu);
    connect(clearHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearIpHistory();
        loadIpHistory();
    });
    
    menu->addAction(clearHistoryAction);
    menu->exec(ui->deviceIpEdt->lineEdit()->mapToGlobal(pos));
    delete menu;
}

void Dialog::loadPortHistory()
{
    QStringList portList = Config::getInstance().getPortHistory();
    ui->devicePortEdt->clear();
    ui->devicePortEdt->addItems(portList);

    if (ui->devicePortEdt->lineEdit()) {
        ui->devicePortEdt->lineEdit()->setFrame(false);
        ui->devicePortEdt->lineEdit()->setTextMargins(0, 0, 0, 0);
        ui->devicePortEdt->lineEdit()->setMaxLength(6);
        ui->devicePortEdt->lineEdit()->setPlaceholderText("5555");
    }
    updateWirelessHistoryMenu();
}

void Dialog::savePortHistory(const QString &port)
{
    if (port.isEmpty()) {
        return;
    }
    
    Config::getInstance().savePortHistory(port);
    
    // 更新ComboBox
    loadPortHistory();
    ui->devicePortEdt->setCurrentText(port);
}

void Dialog::showPortEditMenu(const QPoint &pos)
{
    QMenu *menu = ui->devicePortEdt->lineEdit()->createStandardContextMenu();
    menu->addSeparator();
    
    QAction *clearHistoryAction = new QAction(tr("Clear History"), menu);
    connect(clearHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearPortHistory();
        loadPortHistory();
    });
    
    menu->addAction(clearHistoryAction);
    menu->exec(ui->devicePortEdt->lineEdit()->mapToGlobal(pos));
    delete menu;
}


void Dialog::on_codecModeBox_currentIndexChanged(int index)
{
    // Block signals while updating bitrate to avoid recursive calls
    ui->bitRateEdit->blockSignals(true);
    ui->bitRateBox->blockSignals(true);

    const EncoderPreset *preset = nullptr;
    if (index > 0) {
        preset = &EncoderPresetRegistry::all().at(index - 1);
    }

    if (index == 0) {
        // Default: restore previous settings
        if (m_prevBitRate == 0) {
            ui->bitRateEdit->setText("2");
            ui->bitRateBox->setCurrentText("Mbps");
        } else if (m_prevBitRate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(m_prevBitRate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(m_prevBitRate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }
        // Restore previous max size
        ui->maxSizeBox->setCurrentIndex(m_prevMaxSizeIndex);
    } else {
        // Preset mode: save current settings for Default-mode restoration
        m_prevBitRate = getBitRate();
        m_prevMaxSizeIndex = ui->maxSizeBox->currentIndex();

        // Sync bitrate & maxSize to match the saved encoder tier
        UserBootConfig config = Config::getInstance().getUserBootConfig();
        int level = config.presetLevel;
        quint32 bitrate = preset->levelBitRate(level);
        if (bitrate > 0) {
            if (bitrate % 1000000 == 0) {
                ui->bitRateEdit->setText(QString::number(bitrate / 1000000));
                ui->bitRateBox->setCurrentText("Mbps");
            } else {
                ui->bitRateEdit->setText(QString::number(bitrate / 1000));
                ui->bitRateBox->setCurrentText("Kbps");
            }
        }
        int maxSizeIdx = preset->levelMaxSizeIndex(level);
        if (maxSizeIdx >= 0) {
            ui->maxSizeBox->setCurrentIndex(maxSizeIdx);
        }
    }

    // Show the encoder settings button only for presets with adjustable tiers
    ui->presetConfigBtn->setVisible(preset && preset->levelCount() >= 2);

    ui->bitRateEdit->blockSignals(false);
    ui->bitRateBox->blockSignals(false);
}

void Dialog::on_presetConfigBtn_clicked()
{
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex <= 0) {
        return;
    }
    const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);

    // (Re)create the dialog when the selected preset changes.
    if (!m_presetDialog || m_presetDialog->presetId() != preset.id) {
        m_presetDialog = new PresetConfigDialog(preset, this);
        // Only restore the saved tier on first creation — subsequent opens
        // preserve the user's last selection in the dialog.
        UserBootConfig bootConfig = Config::getInstance().getUserBootConfig();
        m_presetDialog->setLevel(bootConfig.presetLevel);

        // Sync bitrate & maxSize UI in real-time as the user switches tiers.
        connect(m_presetDialog.data(), &PresetConfigDialog::levelChanged,
                this, &Dialog::syncPresetLevelToUi);
    }

    m_presetDialog->exec();

    // Sync after dialog closes — covers the case where the initial tier was
    // restored via setLevel() above and no levelChanged signal fired.
    syncPresetLevelToUi();
}

void Dialog::syncPresetLevelToUi()
{
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex <= 0 || !m_presetDialog) {
        return;
    }
    const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);
    int level = m_presetDialog->selectedLevel();

    // Update bitrate
    quint32 bitrate = preset.levelBitRate(level);
    if (bitrate > 0) {
        ui->bitRateEdit->blockSignals(true);
        ui->bitRateBox->blockSignals(true);
        if (bitrate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(bitrate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(bitrate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }
        ui->bitRateEdit->blockSignals(false);
        ui->bitRateBox->blockSignals(false);
    }

    // Update max size (only when the tier prescribes one)
    int maxSizeIdx = preset.levelMaxSizeIndex(level);
    if (maxSizeIdx >= 0) {
        ui->maxSizeBox->setCurrentIndex(maxSizeIdx);
    }
}

void Dialog::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    WindowChrome::applyWindowChrome(this, ThemeManager::instance().isDark(), WindowChrome::supportsUnifiedTitleBar());
    if (!m_initialSplitApplied) {
        m_initialSplitApplied = true;
        QTimer::singleShot(0, this, [this]() { applyInitialAdbSplitSizes(); });
    }
}

void Dialog::updateRecordUiState()
{
    const bool hasPath = !ui->recordPathEdt->text().trimmed().isEmpty();
    const bool recordOn = ui->recordScreenCheck->isChecked() && hasPath;
    ui->notDisplayCheck->setCheckable(true);
    ui->notDisplayCheck->setEnabled(recordOn);
    if (!recordOn && ui->notDisplayCheck->isChecked()) {
        ui->notDisplayCheck->setChecked(false);
    }
}

DeviceConnType Dialog::classifyDeviceConnType(const QString &serial) const
{
    if (serial.contains(QStringLiteral("._adb-tls-connect._tcp"))
        || m_mdnsEndpoints.contains(serial)) {
        return DeviceConnType::Mdns;
    }

    QString ip;
    QString port;
    if (parseWirelessEndpoint(serial, ip, port)) {
        return DeviceConnType::Wifi;
    }
    return DeviceConnType::Usb;
}

bool Dialog::parseWirelessEndpoint(const QString &serial, QString &ip, QString &port)
{
    static const QRegularExpression endpointRe(
        QStringLiteral("^((?:\\d{1,3}\\.){3}\\d{1,3}|\\[[0-9a-fA-F:]+\\]):(\\d{1,5})$"));
    const QRegularExpressionMatch match = endpointRe.match(serial.trimmed());
    if (!match.hasMatch()) {
        return false;
    }
    bool ok = false;
    const uint portNum = match.captured(2).toUInt(&ok);
    if (!ok || portNum < 1u || portNum > 65535u) {
        return false;
    }
    ip = match.captured(1);
    port = match.captured(2);
    return true;
}

void Dialog::onDevicePanelSelectionChanged(const QString &serial)
{
    const QString trimmed = serial.trimmed();
    if (!trimmed.isEmpty()) {
        const int idx = ui->serialBox->findText(trimmed);
        if (idx >= 0 && ui->serialBox->currentIndex() != idx) {
            ui->serialBox->blockSignals(true);
            ui->serialBox->setCurrentIndex(idx);
            ui->serialBox->blockSignals(false);
        }
        ui->userNameEdt->setText(Config::getInstance().getNickName(trimmed));

        QString ip;
        QString port;
        if (parseWirelessEndpoint(trimmed, ip, port)) {
            ui->deviceIpEdt->setEditText(ip);
            ui->devicePortEdt->setEditText(port);
        }
    } else {
        ui->userNameEdt->clear();
    }
    updateDeviceControlsEnabled();
}

void Dialog::onDevicePanelDoubleClicked(const QString &serial)
{
    const QString trimmed = serial.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    const int idx = ui->serialBox->findText(trimmed);
    if (idx >= 0) {
        ui->serialBox->setCurrentIndex(idx);
    }
    if (m_mirroringSerials.contains(trimmed)
        || !qsc::IDeviceManage::getInstance().getDevice(trimmed).isNull()) {
        on_stopServerBtn_clicked();
    } else {
        on_startServerBtn_clicked();
    }
}

void Dialog::onDeviceCountsChanged(int total, int mirroring)
{
    updateStatusBadges(total, mirroring);
}

void Dialog::updateStatusBadges(int total, int mirroring)
{
    if (m_deviceCountBadge) {
        m_deviceCountBadge->setText(QString::number(total));
        m_deviceCountBadge->setProperty("badgeTone", mirroring > 0 ? "success" : (total > 0 ? "primary" : "muted"));
        ThemeManager::repolish(m_deviceCountBadge);
    }

    if (m_topStatusBadge) {
        if (mirroring > 0) {
            m_topStatusBadge->setText(tr("%1 mirroring").arg(mirroring));
            m_topStatusBadge->setProperty("badgeTone", "success");
        } else if (total > 0) {
            m_topStatusBadge->setText(tr("%1 standby").arg(total));
            m_topStatusBadge->setProperty("badgeTone", "muted");
        } else {
            m_topStatusBadge->setText(tr("0 devices online"));
            m_topStatusBadge->setProperty("badgeTone", "muted");
        }
        ThemeManager::repolish(m_topStatusBadge);
    }
}

void Dialog::updateDeviceControlsEnabled()
{
    const bool hasDevices = ui->serialBox->count() > 0;
    const bool camera = ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA;
    const QString curSerial = ui->serialBox->currentText().trimmed();
    const bool curMirroring = !curSerial.isEmpty() && m_mirroringSerials.contains(curSerial);
    const bool anyMirroring = !m_mirroringSerials.isEmpty();

    ui->userNameEdt->setEnabled(hasDevices);
    ui->updateNameBtn->setEnabled(hasDevices);
    ui->serialBox->setEnabled(hasDevices);
    ui->startServerBtn->setEnabled(hasDevices);
    ui->stopServerBtn->setEnabled(hasDevices);
    ui->stopAllServerBtn->setEnabled(hasDevices || anyMirroring);
    ui->getIPBtn->setEnabled(hasDevices);
    ui->startAdbdBtn->setEnabled(hasDevices);
    ui->installSndcpyBtn->setEnabled(hasDevices && !camera);
    ui->startAudioBtn->setEnabled(hasDevices && !camera);
    ui->stopAudioBtn->setEnabled(hasDevices);

    const QVariant prevRole = ui->stopServerBtn->property("btnRole");
    const QVariant nextRole = curMirroring ? QVariant(QStringLiteral("danger")) : QVariant();
    if (prevRole != nextRole) {
        ui->stopServerBtn->setProperty("btnRole", nextRole);
        ThemeManager::repolish(ui->stopServerBtn);
    }
}

void Dialog::updateSimpleModeButton()
{
    if (!m_simpleModeBtn) {
        return;
    }
    const bool simple = ui->useSingleModeCheck->isChecked();
    m_simpleModeBtn->setText(simple ? tr("Expand Full Mode") : tr("Simple Mode"));
    m_simpleModeBtn->setProperty("active", simple);
    ThemeManager::repolish(m_simpleModeBtn);

    const ThemeTokens &t = ThemeManager::instance().tokens();
    m_simpleModeBtn->setIcon(ThemeManager::instance().icon(
        QStringLiteral("panel-left"), simple ? t.primary : t.textSub, 14));
    m_simpleModeBtn->setIconSize(QSize(14, 14));
}

void Dialog::updateWirelessHistoryMenu()
{
    if (!m_clearHistoryBtn || !m_clearIpHistoryAction
        || !m_clearPortHistoryAction || !m_clearAllHistoryAction) {
        return;
    }
    const int ipCount = Config::getInstance().getIpHistory().size();
    const int portCount = Config::getInstance().getPortHistory().size();
    const bool hasAny = (ipCount > 0) || (portCount > 0);

    m_clearIpHistoryAction->setText(tr("Clear IP History (%1)").arg(ipCount));
    m_clearIpHistoryAction->setEnabled(ipCount > 0);

    m_clearPortHistoryAction->setText(tr("Clear Port History (%1)").arg(portCount));
    m_clearPortHistoryAction->setEnabled(portCount > 0);

    m_clearAllHistoryAction->setEnabled(hasAny);
    m_clearHistoryBtn->setEnabled(hasAny);
}

void Dialog::refreshThemeVisuals()
{
    ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();

    updateSimpleModeButton();

    ui->usbConnectBtn->setIcon(tm.icon(QStringLiteral("usb"), QColor(QStringLiteral("#ffffff")), 15));
    ui->usbConnectBtn->setIconSize(QSize(15, 15));
    ui->wifiConnectBtn->setIcon(tm.icon(QStringLiteral("wifi"), t.text, 15));
    ui->wifiConnectBtn->setIconSize(QSize(15, 15));

    if (m_deviceHeaderRefreshBtn) {
        m_deviceHeaderRefreshBtn->setIcon(tm.icon(QStringLiteral("refresh"), t.textSub, 14));
        m_deviceHeaderRefreshBtn->setIconSize(QSize(14, 14));
    }
    if (m_clearHistoryBtn) {
        m_clearHistoryBtn->setIcon(tm.icon(QStringLiteral("trash"), t.textSub, 13));
        m_clearHistoryBtn->setIconSize(QSize(13, 13));
    }
    static const char *kTabIconNames[3] = { "sliders", "monitor", "settings" };
    for (int i = 0; i < 3; ++i) {
        if (m_tabButtons[i]) {
            const QColor iconColor = m_tabButtons[i]->isChecked() ? t.text : t.textSub;
            m_tabButtons[i]->setIcon(tm.icon(QString::fromLatin1(kTabIconNames[i]), iconColor, 14));
            m_tabButtons[i]->setIconSize(QSize(14, 14));
        }
    }
    if (m_adbTitleIconLabel) {
        m_adbTitleIconLabel->setPixmap(tm.pixmap(QStringLiteral("terminal"), t.textSub, QSize(14, 14)));
    }
    if (m_adbCollapseBtn) {
        m_adbCollapseBtn->setIcon(tm.icon(
            m_adbCollapsed ? QStringLiteral("chevron-right") : QStringLiteral("chevron-down"),
            t.textSub, 14));
        m_adbCollapseBtn->setIconSize(QSize(14, 14));
    }
    if (m_adbMaximizeBtn) {
        m_adbMaximizeBtn->setIcon(tm.icon(
            m_adbMaximized ? QStringLiteral("restore") : QStringLiteral("maximize"),
            t.textSub, 14));
        m_adbMaximizeBtn->setIconSize(QSize(14, 14));
    }

    ui->selectRecordPathBtn->setIcon(tm.icon(QStringLiteral("folder"), t.textSub, 14));
    ui->selectRecordPathBtn->setIconSize(QSize(14, 14));
    ui->refreshCameraBtn->setIcon(tm.icon(QStringLiteral("refresh"), t.textSub, 13));
    ui->refreshCameraBtn->setIconSize(QSize(13, 13));
    ui->refreshGameScriptBtn->setIcon(tm.icon(QStringLiteral("refresh"), t.textSub, 13));
    ui->refreshGameScriptBtn->setIconSize(QSize(13, 13));
    if (m_refreshAppsBtn) {
        m_refreshAppsBtn->setIcon(tm.icon(QStringLiteral("refresh"), t.textSub, 13));
        m_refreshAppsBtn->setIconSize(QSize(13, 13));
    }

    if (m_configThemeBox) {
        const int idx = m_configThemeBox->findData(tm.themeName());
        if (idx >= 0 && m_configThemeBox->currentIndex() != idx) {
            m_configThemeBox->blockSignals(true);
            m_configThemeBox->setCurrentIndex(idx);
            m_configThemeBox->blockSignals(false);
        }
    }
}

int Dialog::startConfigTopNaturalHeight() const
{
    if (!m_startConfigCardsWidget) {
        return 380;
    }
    if (QLayout *l = m_startConfigCardsWidget->layout()) {
        l->activate();
    }
    const int hintH = m_startConfigCardsWidget->sizeHint().height();
    return qMax(260, hintH + 2);
}

void Dialog::applyInitialAdbSplitSizes()
{
    if (!m_adbSplitter || m_adbCollapsed || m_adbMaximized) {
        return;
    }
    const int totalH = m_adbSplitter->height();
    if (totalH <= 0) {
        return;
    }
    const int handleH = m_adbSplitter->handleWidth();
    const int usableH = qMax(200, totalH - handleH);
    const int naturalTop = startConfigTopNaturalHeight();
    const int topH = qMin(naturalTop, qMax(100, usableH - 120));
    const int bottomH = qMax(120, usableH - topH);
    m_adbSplitter->setSizes(QList<int>() << topH << bottomH);
}

void Dialog::onAdbSplitterDoubleClicked()
{
    if (!m_adbSplitter) {
        return;
    }
    if (m_adbCollapsed) {
        toggleAdbCollapsed();
        return;
    }
    if (m_adbMaximized) {
        toggleAdbMaximized();
        return;
    }

    const QList<int> currentSizes = m_adbSplitter->sizes();
    if (currentSizes.size() < 2) {
        return;
    }
    const int total = currentSizes[0] + currentSizes[1];
    const int minTop = m_startConfigTopScroll ? m_startConfigTopScroll->minimumHeight() : 100;
    const int naturalTop = qMin(startConfigTopNaturalHeight(), qMax(minTop, total - 120));

    if (currentSizes[0] > minTop + 24) {
        m_adbSplitter->setSizes(QList<int>() << minTop << qMax(120, total - minTop));
    } else {
        m_adbSplitter->setSizes(QList<int>() << naturalTop << qMax(120, total - naturalTop));
    }
}

void Dialog::toggleAdbCollapsed()
{
    if (!m_adbSplitter || !m_adbCard || !m_adbBodyWidget || !m_adbHeaderWidget) {
        return;
    }

    if (m_adbMaximized && !m_adbCollapsed) {
        toggleAdbMaximized();
    }

    m_adbCollapsed = !m_adbCollapsed;
    if (m_adbCollapsed) {
        m_savedSplitterSizes = m_adbSplitter->sizes();
        m_adbBodyWidget->hide();
        const int headerH = m_adbHeaderWidget->height() + 2;
        m_adbCard->setMinimumHeight(headerH);
        m_adbCard->setMaximumHeight(headerH);
    } else {
        m_adbCard->setMinimumHeight(110);
        m_adbCard->setMaximumHeight(QWIDGETSIZE_MAX);
        m_adbBodyWidget->show();
        if (m_savedSplitterSizes.size() == 2 && m_savedSplitterSizes[1] >= 110) {
            m_adbSplitter->setSizes(m_savedSplitterSizes);
        } else {
            applyInitialAdbSplitSizes();
        }
    }

    if (m_adbCollapseBtn) {
        const ThemeTokens &t = ThemeManager::instance().tokens();
        m_adbCollapseBtn->setIcon(ThemeManager::instance().icon(
            m_adbCollapsed ? QStringLiteral("chevron-right") : QStringLiteral("chevron-down"),
            t.textSub, 14));
    }
}

void Dialog::toggleAdbMaximized()
{
    if (!m_adbSplitter || !m_startConfigTopScroll) {
        return;
    }

    if (m_adbCollapsed && !m_adbMaximized) {
        toggleAdbCollapsed();
    }

    m_adbMaximized = !m_adbMaximized;
    if (m_adbMaximized) {
        m_savedSplitterSizes = m_adbSplitter->sizes();
        m_startConfigTopScroll->hide();
    } else {
        m_startConfigTopScroll->show();
        if (m_savedSplitterSizes.size() == 2 && m_savedSplitterSizes[0] >= 100) {
            m_adbSplitter->setSizes(m_savedSplitterSizes);
        } else {
            applyInitialAdbSplitSizes();
        }
    }

    if (m_adbMaximizeBtn) {
        const ThemeTokens &t = ThemeManager::instance().tokens();
        m_adbMaximizeBtn->setIcon(ThemeManager::instance().icon(
            m_adbMaximized ? QStringLiteral("restore") : QStringLiteral("maximize"),
            t.textSub, 14));
        m_adbMaximizeBtn->setToolTip(m_adbMaximized
            ? tr("Restore Split View")
            : tr("Maximize ADB Panel"));
    }
}

void Dialog::onDeviceFpsUpdated(const QString &serial, int fps)
{
    if (!m_mirroringSerials.contains(serial)) {
        return;
    }
    m_mirroringFps.insert(serial, fps);
    if (m_deviceListPanel) {
        m_deviceListPanel->setDeviceMirrorState(serial, true, fps);
    }
}

void Dialog::detachFpsObserver(const QString &serial)
{
    DeviceFpsObserver *observer = m_fpsObservers.take(serial);
    if (!observer) {
        return;
    }
    if (auto device = qsc::IDeviceManage::getInstance().getDevice(serial)) {
        device->deRegisterDeviceObserver(observer);
    }
    delete observer;
}

void Dialog::detachAllFpsObservers()
{
    const QHash<QString, DeviceFpsObserver *> observers = m_fpsObservers;
    m_fpsObservers.clear();
    for (auto it = observers.cbegin(); it != observers.cend(); ++it) {
        if (auto device = qsc::IDeviceManage::getInstance().getDevice(it.key())) {
            device->deRegisterDeviceObserver(it.value());
        }
        delete it.value();
    }
}
