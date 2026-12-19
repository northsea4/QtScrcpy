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
#include <QPainter>
#include <QPixmap>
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

QWidget *makeStackedField(const QString &labelText, QWidget *field, QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(makeFieldLabel(labelText, box));
    layout->addWidget(field);
    return box;
}

QPixmap makeStatusDotPixmap(const QColor &color)
{
    const int dpr = 2;
    const int size = 6;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(QRectF(0.25, 0.25, size - 0.5, size - 0.5));
    return pm;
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
    if (!WindowChrome::supportsUnifiedTitleBar()) {
        m_topTitleBar->setProperty("topBarVariant", "surface");
    }
    m_topTitleBar->setFixedHeight(38);

    auto *topBarLayout = new QHBoxLayout(m_topTitleBar);
    topBarLayout->setSpacing(8);

    m_topStatusPill = new QFrame(m_topTitleBar);
    m_topStatusPill->setProperty("statusPill", true);
    m_topStatusPill->setProperty("statusTone", "muted");
    m_topStatusPill->setFixedHeight(22);
    m_topStatusPill->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto *statusPillLayout = new QHBoxLayout(m_topStatusPill);
    statusPillLayout->setContentsMargins(8, 0, 8, 0);
    statusPillLayout->setSpacing(6);
    m_topStatusDot = new QLabel(m_topStatusPill);
    m_topStatusDot->setFixedSize(6, 6);
    m_topStatusBadge = new QLabel(tr("0 devices online"), m_topStatusPill);
    m_topStatusBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    statusPillLayout->addWidget(m_topStatusDot, 0, Qt::AlignVCenter);
    statusPillLayout->addWidget(m_topStatusBadge, 0, Qt::AlignVCenter);

    m_simpleModeBtn = new QPushButton(tr("Simple Mode"), m_topTitleBar);
    m_simpleModeBtn->setProperty("topBarBtn", true);
    m_simpleModeBtn->setCursor(Qt::PointingHandCursor);
    m_simpleModeBtn->setFixedHeight(22);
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

        const QString ver = QCoreApplication::applicationVersion().trimmed();
        const QString verText = (ver.isEmpty() || ver == QStringLiteral("0.0.0"))
            ? QStringLiteral("dev")
            : QStringLiteral("v%1").arg(ver);
        m_topVersionBadge = new QLabel(verText, m_topTitleBar);
        m_topVersionBadge->setProperty("badgeStyle", "chip");
        m_topVersionBadge->setFixedHeight(20);
        m_topVersionBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        m_topVersionBadge->setAlignment(Qt::AlignCenter);
        topBarLayout->addWidget(m_topVersionBadge, 0, Qt::AlignVCenter);

        topBarLayout->addStretch(1);
        topBarLayout->addWidget(m_topStatusPill, 0, Qt::AlignVCenter);
        topBarLayout->addWidget(m_simpleModeBtn, 0, Qt::AlignVCenter);
    } else {
        topBarLayout->setContentsMargins(12, 0, 12, 0);
        topBarLayout->addWidget(m_topStatusPill, 0, Qt::AlignVCenter);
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
    m_deviceCountBadge = new QLabel(tr("%1 devices").arg(0), devicesCard);
    m_deviceCountBadge->setProperty("badgeStyle", "chip");
    m_deviceCountBadge->setFixedHeight(20);
    m_deviceCountBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_deviceCountBadge->setAlignment(Qt::AlignCenter);

    m_autoRefreshPill = new QPushButton(tr("Auto Refresh"), devicesCard);
    m_autoRefreshPill->setProperty("btnRole", "togglePill");
    m_autoRefreshPill->setCheckable(true);
    m_autoRefreshPill->setFixedHeight(22);
    m_autoRefreshPill->setCursor(Qt::PointingHandCursor);
    connect(m_autoRefreshPill, &QPushButton::toggled, this, [this](bool checked) {
        if (ui->autoUpdatecheckBox->isChecked() != checked) {
            ui->autoUpdatecheckBox->setChecked(checked);
        }
    });
    connect(ui->autoUpdatecheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_autoRefreshPill && m_autoRefreshPill->isChecked() != checked) {
            m_autoRefreshPill->blockSignals(true);
            m_autoRefreshPill->setChecked(checked);
            m_autoRefreshPill->blockSignals(false);
        }
    });

    m_deviceHeaderRefreshBtn = new QToolButton(devicesCard);
    m_deviceHeaderRefreshBtn->setProperty("btnRole", "icon");
    m_deviceHeaderRefreshBtn->setFixedSize(24, 24);
    m_deviceHeaderRefreshBtn->setCursor(Qt::PointingHandCursor);
    m_deviceHeaderRefreshBtn->setToolTip(tr("Refresh Devices"));
    connect(m_deviceHeaderRefreshBtn, &QToolButton::clicked, this, &Dialog::on_updateDevice_clicked);

    devicesHeaderRow->addWidget(devicesTitleLbl, 0, Qt::AlignVCenter);
    devicesHeaderRow->addWidget(m_deviceCountBadge, 0, Qt::AlignVCenter);
    devicesHeaderRow->addStretch(1);
    devicesHeaderRow->addWidget(m_autoRefreshPill, 0, Qt::AlignVCenter);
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

    m_tabTargetLabel = new QLabel(tr("Target: %1").arg(tr("No device connected")), ui->rightWidget);
    m_tabTargetLabel->setProperty("textTone", "dim");
    QFont targetMonoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    targetMonoFont.setPointSize(11);
    m_tabTargetLabel->setFont(targetMonoFont);

    segBarRow->addWidget(m_segmentedBar, 0, Qt::AlignLeft | Qt::AlignVCenter);
    segBarRow->addStretch(1);
    segBarRow->addWidget(m_tabTargetLabel, 0, Qt::AlignRight | Qt::AlignVCenter);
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
    m_adbSplitter->setHandleToolTip(tr("Drag to resize, double-click to toggle"));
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

    // 卡片 1：画面与编解码配置（1:1 对齐原型）
    auto *videoCard = new QFrame(m_startConfigCardsWidget);
    videoCard->setProperty("card", true);
    auto *videoCardLayout = new QVBoxLayout(videoCard);
    videoCardLayout->setContentsMargins(10, 8, 10, 8);
    videoCardLayout->setSpacing(7);

    auto *videoTitleRow = new QHBoxLayout();
    videoTitleRow->setContentsMargins(0, 0, 0, 0);
    videoTitleRow->setSpacing(6);
    auto *videoTitleLbl = new QLabel(tr("Video & Codec Configuration"), videoCard);
    videoTitleLbl->setProperty("sectionTitle", true);
    m_decodeModeHintLabel = new QLabel(tr("FFmpeg Universal Decode"), videoCard);
    m_decodeModeHintLabel->setProperty("textTone", "dim");
    m_decodeModeHintLabel->setFont(targetMonoFont);
    videoTitleRow->addWidget(videoTitleLbl);
    videoTitleRow->addStretch(1);
    videoTitleRow->addWidget(m_decodeModeHintLabel);
    videoCardLayout->addLayout(videoTitleRow);

    // 行 1：视频源 + 摄像头 + 刷新
    auto *rowVideoSrc = new QHBoxLayout();
    rowVideoSrc->setContentsMargins(0, 0, 0, 0);
    rowVideoSrc->setSpacing(6);
    auto *videoSrcLbl = makeFieldLabel(tr("Video Source"), videoCard);
    videoSrcLbl->setFixedWidth(54);
    ui->cameraFacingLabel->setText(tr("Camera"));
    ui->cameraFacingLabel->setProperty("textTone", "sub");
    ui->refreshCameraBtn->setText(tr("Refresh"));
    ui->refreshCameraBtn->setCursor(Qt::PointingHandCursor);
    rowVideoSrc->addWidget(videoSrcLbl);
    rowVideoSrc->addWidget(ui->videoSourceBox, 4);
    rowVideoSrc->addSpacing(4);
    rowVideoSrc->addWidget(ui->cameraFacingLabel);
    rowVideoSrc->addWidget(ui->cameraFacingBox, 5);
    rowVideoSrc->addWidget(ui->refreshCameraBtn, 0);
    videoCardLayout->addLayout(rowVideoSrc);

    // 行 2：比特率 + 最大尺寸 + 锁定方向 三段同行
    auto *rowQuality = new QHBoxLayout();
    rowQuality->setContentsMargins(0, 0, 0, 0);
    rowQuality->setSpacing(6);
    auto *bitRateLbl = makeFieldLabel(tr("Bit Rate"), videoCard);
    bitRateLbl->setFixedWidth(54);
    ui->bitRateEdit->setMinimumWidth(48);
    ui->bitRateEdit->setMaximumWidth(64);
    ui->bitRateEdit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    ui->bitRateBox->setFixedWidth(92);
    auto *maxSizeLbl = makeFieldLabel(tr("Max Size"), videoCard);
    auto *orientLbl = makeFieldLabel(tr("Lock Orientation"), videoCard);
    rowQuality->addWidget(bitRateLbl);
    rowQuality->addWidget(ui->bitRateEdit, 0);
    rowQuality->addWidget(ui->bitRateBox, 0);
    rowQuality->addSpacing(4);
    rowQuality->addWidget(maxSizeLbl);
    rowQuality->addWidget(ui->maxSizeBox, 1);
    rowQuality->addSpacing(4);
    rowQuality->addWidget(orientLbl);
    rowQuality->addWidget(ui->lockOrientationBox, 1);
    videoCardLayout->addLayout(rowQuality);

#ifdef Q_OS_MACOS
    // 行 3：解码模式（macOS）
    auto *rowDecode = new QHBoxLayout();
    rowDecode->setContentsMargins(0, 0, 0, 0);
    rowDecode->setSpacing(6);
    ui->decodeModeLabel->setText(tr("Decode Mode"));
    ui->decodeModeLabel->setProperty("textTone", "sub");
    ui->decodeModeLabel->setFixedWidth(54);
    rowDecode->addWidget(ui->decodeModeLabel);
    rowDecode->addWidget(ui->decodeModeBox, 1);
    videoCardLayout->addLayout(rowDecode);
    connect(ui->decodeModeBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateDecodeModeHint(); });
#endif

    // 行 4：编码模式 + 编码器设置...（始终可见，非可调预设时置灰，可调时主蓝高亮）
    auto *rowCodec = new QHBoxLayout();
    rowCodec->setContentsMargins(0, 0, 0, 0);
    rowCodec->setSpacing(6);
    auto *codecModeLbl = makeFieldLabel(tr("Codec Mode"), videoCard);
    codecModeLbl->setFixedWidth(54);
    ui->presetConfigBtn->setText(tr("Encoder Settings..."));
    ui->presetConfigBtn->setCursor(Qt::PointingHandCursor);
    ui->presetConfigBtn->setVisible(true);
    ui->presetConfigBtn->setEnabled(false);
    rowCodec->addWidget(codecModeLbl);
    rowCodec->addWidget(ui->codecModeBox, 1);
    rowCodec->addWidget(ui->presetConfigBtn, 0);
    videoCardLayout->addLayout(rowCodec);
    topCardsLayout->addWidget(videoCard);

    // 卡片 2：录屏、键鼠脚本与 2x5 微卡片复选框（1:1 对齐原型）
    auto *optionsCard = new QFrame(m_startConfigCardsWidget);
    optionsCard->setProperty("card", true);
    auto *optionsCardLayout = new QVBoxLayout(optionsCard);
    optionsCardLayout->setContentsMargins(10, 8, 10, 8);
    optionsCardLayout->setSpacing(7);

    auto *optionsTitleLbl = new QLabel(tr("Recording, Keymap & Runtime Options"), optionsCard);
    optionsTitleLbl->setProperty("sectionTitle", true);
    optionsCardLayout->addWidget(optionsTitleLbl);

    // 行 1：录屏格式 + 录屏路径 + 选择路径
    auto *recordPathRow = new QHBoxLayout();
    recordPathRow->setContentsMargins(0, 0, 0, 0);
    recordPathRow->setSpacing(6);
    auto *recordPathLbl = makeFieldLabel(tr("Record Path"), optionsCard);
    recordPathLbl->setFixedWidth(54);
    ui->formatBox->setFixedWidth(86);
    ui->recordPathEdt->setPlaceholderText(tr("Select recording output directory..."));
    ui->selectRecordPathBtn->setText(tr("Select Path"));
    ui->selectRecordPathBtn->setCursor(Qt::PointingHandCursor);
    recordPathRow->addWidget(recordPathLbl);
    recordPathRow->addWidget(ui->formatBox, 0);
    recordPathRow->addWidget(ui->recordPathEdt, 1);
    recordPathRow->addWidget(ui->selectRecordPathBtn, 0);
    optionsCardLayout->addLayout(recordPathRow);

    // 行 2：键鼠脚本 + 刷新脚本 + 应用（主蓝）
    auto *scriptRow = new QHBoxLayout();
    scriptRow->setContentsMargins(0, 0, 0, 0);
    scriptRow->setSpacing(6);
    auto *scriptLbl = makeFieldLabel(tr("Keymap Script"), optionsCard);
    scriptLbl->setFixedWidth(54);
    ui->refreshGameScriptBtn->setText(tr("Refresh Script"));
    ui->refreshGameScriptBtn->setCursor(Qt::PointingHandCursor);
    ui->applyScriptBtn->setText(tr("Apply"));
    ui->applyScriptBtn->setProperty("btnRole", "primary");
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
        ui->recordScreenCheck,
        ui->notDisplayCheck,
        ui->useReverseCheck,
        ui->fpsCheck,
        ui->alwaysTopCheck,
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
    auto *stayAwakeCheck = ui->stayAwakeCheck;
    const QString stayAwakeLabel = stayAwakeCheck->text();
    stayAwakeCheck->setAccessibleName(stayAwakeLabel);
    stayAwakeCheck->setText(stayAwakeLabel + QStringLiteral(" ?"));
    optionsCardLayout->addLayout(checksGrid);
    topCardsLayout->addWidget(optionsCard);

    m_startConfigTopScroll->setWidget(m_startConfigCardsWidget);
    m_adbSplitter->addWidget(m_startConfigTopScroll);

    // 下半区：ADB 命令与日志卡片（Header 单行融合命令输入与操作按钮）
    m_adbCard = new QFrame(m_adbSplitter);
    m_adbCard->setProperty("card", true);
    m_adbCard->setMinimumHeight(110);
    m_adbCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *adbCardLayout = new QVBoxLayout(m_adbCard);
    adbCardLayout->setContentsMargins(0, 0, 0, 0);
    adbCardLayout->setSpacing(0);

    m_adbHeaderWidget = new QWidget(m_adbCard);
    m_adbHeaderWidget->setFixedHeight(40);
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

    m_adbLogCountBadge = new QLabel(tr("%1 lines").arg(0), m_adbHeaderWidget);
    m_adbLogCountBadge->setProperty("badgeStyle", "chip");
    m_adbLogCountBadge->setFixedHeight(20);
    m_adbLogCountBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_adbLogCountBadge->setAlignment(Qt::AlignCenter);

    ui->adbCommandEdt->setMinimumWidth(110);
    ui->adbCommandEdt->setProperty("compact", true);
    ui->adbCommandEdt->setFixedHeight(28);
    ui->adbCommandBtn->setText(tr("Execute"));
    ui->adbCommandBtn->setProperty("btnRole", "primary");
    ui->adbCommandBtn->setProperty("compact", true);
    ui->adbCommandBtn->setFixedHeight(28);
    ui->adbCommandBtn->setCursor(Qt::PointingHandCursor);
    ui->stopAdbBtn->setText(tr("Terminate"));
    ui->stopAdbBtn->setProperty("compact", true);
    ui->stopAdbBtn->setFixedHeight(28);
    ui->stopAdbBtn->setCursor(Qt::PointingHandCursor);
    ui->clearOut->setText(tr("Clear"));
    ui->clearOut->setProperty("compact", true);
    ui->clearOut->setFixedHeight(28);
    ui->clearOut->setCursor(Qt::PointingHandCursor);

    m_adbMaximizeBtn = new QToolButton(m_adbHeaderWidget);
    m_adbMaximizeBtn->setProperty("btnRole", "icon");
    m_adbMaximizeBtn->setFixedSize(28, 28);
    m_adbMaximizeBtn->setCursor(Qt::PointingHandCursor);
    m_adbMaximizeBtn->setToolTip(tr("Maximize ADB Panel"));
    connect(m_adbMaximizeBtn, &QToolButton::clicked, this, &Dialog::toggleAdbMaximized);

    adbHeaderLayout->addWidget(m_adbCollapseBtn, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(m_adbTitleIconLabel, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(adbTitleLbl, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(m_adbLogCountBadge, 0, Qt::AlignVCenter);
    adbHeaderLayout->addSpacing(4);
    adbHeaderLayout->addWidget(ui->adbCommandEdt, 1, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(ui->adbCommandBtn, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(ui->stopAdbBtn, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(ui->clearOut, 0, Qt::AlignVCenter);
    adbHeaderLayout->addWidget(m_adbMaximizeBtn, 0, Qt::AlignVCenter);
    adbCardLayout->addWidget(m_adbHeaderWidget);

    m_adbBodyWidget = new QWidget(m_adbCard);
    auto *adbBodyLayout = new QVBoxLayout(m_adbBodyWidget);
    adbBodyLayout->setContentsMargins(10, 4, 10, 8);
    adbBodyLayout->setSpacing(0);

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
    advancedDisplayLayout->addWidget(m_advancedDisplayCard);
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

    // 隐藏已抽空复用的旧 .ui 容器与代理控件（保留指针与 connectSlotsByName 完整性）
    ui->autoUpdatecheckBox->hide();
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
    m_advancedDisplayCard = new QFrame(this);
    m_advancedDisplayCard->setProperty("card", true);
    auto *cardLayout = new QVBoxLayout(m_advancedDisplayCard);
    cardLayout->setContentsMargins(12, 10, 12, 12);
    cardLayout->setSpacing(10);

    // Header: 标题 + 副标题 + 右侧 checkCard 总开关
    auto *headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(10);

    auto *titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    auto *titleLbl = new QLabel(tr("Advanced Display / Virtual Screen"), m_advancedDisplayCard);
    titleLbl->setProperty("sectionTitle", true);
    auto *subLbl = new QLabel(tr("Specify an existing Display ID or create a resizable virtual display"), m_advancedDisplayCard);
    subLbl->setProperty("textTone", "dim");
    titleCol->addWidget(titleLbl);
    titleCol->addWidget(subLbl);

    m_advancedDisplayCheck = new QCheckBox(tr("Enable Advanced Display"), m_advancedDisplayCard);
    m_advancedDisplayCheck->setProperty("checkCard", true);
    m_advancedDisplayCheck->setChecked(false);
    m_advancedDisplayCheck->setCursor(Qt::PointingHandCursor);

    headerRow->addLayout(titleCol, 1);
    headerRow->addWidget(m_advancedDisplayCheck, 0, Qt::AlignVCenter);
    cardLayout->addLayout(headerRow);
    cardLayout->addWidget(makeHorizontalDivider(m_advancedDisplayCard));

    // 主体字段区（总开关关闭时统一置灰）
    m_advancedDisplayBody = new QWidget(m_advancedDisplayCard);
    auto *bodyLayout = new QVBoxLayout(m_advancedDisplayBody);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(10);

    auto *formGrid = new QGridLayout();
    formGrid->setContentsMargins(0, 0, 0, 0);
    formGrid->setHorizontalSpacing(10);
    formGrid->setVerticalSpacing(8);

    m_displayModeBox = new QComboBox(m_advancedDisplayBody);
    m_displayModeBox->addItem(tr("Primary display"));
    m_displayModeBox->addItem(tr("Existing display ID"));
    m_displayModeBox->addItem(tr("New virtual display"));

    m_displayIdEdit = new QLineEdit(m_advancedDisplayBody);
    m_displayIdEdit->setPlaceholderText("1");

    m_newDisplayEdit = new QLineEdit(m_advancedDisplayBody);
    m_newDisplayEdit->setPlaceholderText("1920x1080/240");

    m_cropEdit = new QLineEdit(m_advancedDisplayBody);
    m_cropEdit->setPlaceholderText("width:height:x:y");

    m_displayImePolicyBox = new QComboBox(m_advancedDisplayBody);
    m_displayImePolicyBox->addItem(tr("Server default"), "");
    m_displayImePolicyBox->addItem("local", "local");
    m_displayImePolicyBox->addItem("fallback", "fallback");
    m_displayImePolicyBox->addItem("hide", "hide");

    auto *startAppWidget = new QWidget(m_advancedDisplayBody);
    auto *startAppLayout = new QHBoxLayout(startAppWidget);
    startAppLayout->setContentsMargins(0, 0, 0, 0);
    startAppLayout->setSpacing(6);
    m_startAppBox = new QComboBox(startAppWidget);
    m_startAppBox->setEditable(true);
    m_startAppBox->setInsertPolicy(QComboBox::NoInsert);
    m_startAppBox->setPlaceholderText("com.android.settings");
    m_startAppBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_refreshAppsBtn = new QPushButton(tr("Refresh"), startAppWidget);
    m_refreshAppsBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_refreshAppsBtn->setCursor(Qt::PointingHandCursor);
    startAppLayout->addWidget(m_startAppBox, 1);
    startAppLayout->addWidget(m_refreshAppsBtn, 0);

    formGrid->addWidget(makeStackedField(tr("Display mode"), m_displayModeBox, m_advancedDisplayBody), 0, 0);
    formGrid->addWidget(makeStackedField(tr("Display ID"), m_displayIdEdit, m_advancedDisplayBody), 0, 1);
    formGrid->addWidget(makeStackedField(tr("Virtual size / DPI"), m_newDisplayEdit, m_advancedDisplayBody), 1, 0);
    formGrid->addWidget(makeStackedField(tr("Crop"), m_cropEdit, m_advancedDisplayBody), 1, 1);
    formGrid->addWidget(makeStackedField(tr("IME policy"), m_displayImePolicyBox, m_advancedDisplayBody), 2, 0);
    formGrid->addWidget(makeStackedField(tr("Start app"), startAppWidget, m_advancedDisplayBody), 2, 1);
    formGrid->setColumnStretch(0, 1);
    formGrid->setColumnStretch(1, 1);
    bodyLayout->addLayout(formGrid);

    auto *checksGrid = new QGridLayout();
    checksGrid->setContentsMargins(0, 2, 0, 0);
    checksGrid->setHorizontalSpacing(8);
    checksGrid->setVerticalSpacing(6);

    m_flexDisplayCheck = new QCheckBox(tr("Resize virtual display with window"), m_advancedDisplayBody);
    m_vdSystemDecorationsCheck = new QCheckBox(tr("Show system decorations"), m_advancedDisplayBody);
    m_vdSystemDecorationsCheck->setChecked(true);
    m_vdDestroyContentCheck = new QCheckBox(tr("Destroy content on close"), m_advancedDisplayBody);
    m_vdDestroyContentCheck->setChecked(true);
    m_keepActiveCheck = new QCheckBox(tr("Keep device active"), m_advancedDisplayBody);

    QCheckBox *advChecks[4] = {
        m_flexDisplayCheck,
        m_vdSystemDecorationsCheck,
        m_vdDestroyContentCheck,
        m_keepActiveCheck
    };
    for (int i = 0; i < 4; ++i) {
        advChecks[i]->setProperty("checkCard", true);
        advChecks[i]->setCursor(Qt::PointingHandCursor);
        checksGrid->addWidget(advChecks[i], i / 2, i % 2);
    }
    checksGrid->setColumnStretch(0, 1);
    checksGrid->setColumnStretch(1, 1);
    bodyLayout->addLayout(checksGrid);

    cardLayout->addWidget(m_advancedDisplayBody);

    connect(m_advancedDisplayCheck, &QCheckBox::toggled, this, &Dialog::updateAdvancedDisplayUi);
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
    cardOuterLayout->setContentsMargins(12, 10, 12, 10);
    cardOuterLayout->setSpacing(9);

    // Header
    auto *headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(8);
    auto *cardTitleLbl = new QLabel(tr("Application Configuration (config.ini)"), card);
    cardTitleLbl->setProperty("sectionTitle", true);
    auto *hintLbl = new QLabel(tr("mDNS applies immediately · OpenGL requires restart"), card);
    hintLbl->setProperty("textTone", "dim");
    headerRow->addWidget(cardTitleLbl);
    headerRow->addStretch(1);
    headerRow->addWidget(hintLbl);
    cardOuterLayout->addLayout(headerRow);
    cardOuterLayout->addWidget(makeHorizontalDivider(card));

    // 外观主题切换行（深空暗色 | 极光浅色 紧凑分段胶囊）
    auto *themeRow = new QHBoxLayout();
    themeRow->setContentsMargins(0, 0, 0, 0);
    themeRow->setSpacing(8);
    auto *themeLbl = makeFieldLabel(tr("Theme"), card);
    auto *themeTipLbl = new QLabel(tr("Takes effect immediately."), card);
    themeTipLbl->setProperty("textTone", "dim");

    auto *themeSegBar = new QFrame(card);
    themeSegBar->setProperty("segmentedBar", true);
    themeSegBar->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto *themeSegLayout = new QHBoxLayout(themeSegBar);
    themeSegLayout->setContentsMargins(3, 3, 3, 3);
    themeSegLayout->setSpacing(3);

    m_themeButtonGroup = new QButtonGroup(this);
    m_themeButtonGroup->setExclusive(true);

    m_themeDarkBtn = new QPushButton(tr("Pro Dark"), themeSegBar);
    m_themeDarkBtn->setProperty("btnRole", "segTab");
    m_themeDarkBtn->setCheckable(true);
    m_themeDarkBtn->setCursor(Qt::PointingHandCursor);

    m_themeLightBtn = new QPushButton(tr("Pro Light"), themeSegBar);
    m_themeLightBtn->setProperty("btnRole", "segTab");
    m_themeLightBtn->setCheckable(true);
    m_themeLightBtn->setCursor(Qt::PointingHandCursor);

    m_themeButtonGroup->addButton(m_themeDarkBtn, 0);
    m_themeButtonGroup->addButton(m_themeLightBtn, 1);
    themeSegLayout->addWidget(m_themeDarkBtn);
    themeSegLayout->addWidget(m_themeLightBtn);

    connect(m_themeDarkBtn, &QPushButton::clicked, this, [this]() {
        applySelectedTheme(QStringLiteral("dark"));
    });
    connect(m_themeLightBtn, &QPushButton::clicked, this, [this]() {
        applySelectedTheme(QStringLiteral("light"));
    });

    themeRow->addWidget(themeLbl, 0, Qt::AlignVCenter);
    themeRow->addWidget(themeTipLbl, 0, Qt::AlignVCenter);
    themeRow->addStretch(1);
    themeRow->addWidget(themeSegBar, 0, Qt::AlignVCenter);
    cardOuterLayout->addLayout(themeRow);

    // 2 列 × 5 行紧凑网格（默认 700px 高度一屏完整露出无需滚动）
    auto *grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(7);

    m_configLanguageBox = new QComboBox(card);
    m_configLanguageBox->addItem(tr("Automatic"), "Auto");
    m_configLanguageBox->addItem("简体中文", "zh_CN");
    m_configLanguageBox->addItem("English", "en_US");
    m_configLanguageBox->addItem("日本語", "ja_JP");
    m_configLanguageBox->addItem("한국어", "ko_KR");

    m_configTitleEdit = new QLineEdit(card);

    m_configPushPathEdit = new QLineEdit(card);
    m_configPushPathEdit->setPlaceholderText("/sdcard/");

    m_configMaxFpsSpin = new QSpinBox(card);
    m_configMaxFpsSpin->setRange(0, 1000);
    m_configMaxFpsSpin->setSpecialValueText(tr("Unlimited"));

    m_configOpenGlBox = new QComboBox(card);
    m_configOpenGlBox->addItem(tr("Automatic"), -1);
    m_configOpenGlBox->addItem(tr("Software OpenGL"), 0);
    m_configOpenGlBox->addItem(tr("OpenGL ES"), 1);
    m_configOpenGlBox->addItem(tr("Desktop OpenGL"), 2);
    m_configOpenGlBox->setToolTip(tr("Takes effect after restarting QtScrcpy."));

    m_configLogLevelBox = new QComboBox(card);
    m_configLogLevelBox->addItem("verbose", "verbose");
    m_configLogLevelBox->addItem("debug", "debug");
    m_configLogLevelBox->addItem("info", "info");
    m_configLogLevelBox->addItem("warn", "warn");
    m_configLogLevelBox->addItem("error", "error");

    m_configServerPathEdit = new QLineEdit(card);
    m_configServerPathEdit->setPlaceholderText("/data/local/tmp/scrcpy-server.jar");

    m_configAdbPathEdit = new QLineEdit(card);
    m_configAdbPathEdit->setPlaceholderText(tr("Use bundled ADB"));

    m_configCodecOptionsEdit = new QLineEdit(card);
    m_configCodecOptionsEdit->setPlaceholderText("profile=1,level=2");

    m_configCodecNameEdit = new QLineEdit(card);
    m_configCodecNameEdit->setPlaceholderText("OMX.qcom.video.encoder.avc");

    grid->addWidget(makeStackedField(tr("Language"), m_configLanguageBox, card), 0, 0);
    grid->addWidget(makeStackedField(tr("Window title"), m_configTitleEdit, card), 0, 1);
    grid->addWidget(makeStackedField(tr("Push file path"), m_configPushPathEdit, card), 1, 0);
    grid->addWidget(makeStackedField(tr("Maximum FPS (0 = Unlimited)"), m_configMaxFpsSpin, card), 1, 1);
    grid->addWidget(makeStackedField(tr("OpenGL backend"), m_configOpenGlBox, card), 2, 0);
    grid->addWidget(makeStackedField(tr("Log level"), m_configLogLevelBox, card), 2, 1);
    grid->addWidget(makeStackedField(tr("Device server path"), m_configServerPathEdit, card), 3, 0);
    grid->addWidget(makeStackedField(tr("ADB executable"), m_configAdbPathEdit, card), 3, 1);
    grid->addWidget(makeStackedField(tr("Codec options"), m_configCodecOptionsEdit, card), 4, 0);
    grid->addWidget(makeStackedField(tr("Codec name"), m_configCodecNameEdit, card), 4, 1);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    cardOuterLayout->addLayout(grid);

    // 底部 2 列微卡片复选区
    auto *boolRow = new QHBoxLayout();
    boolRow->setContentsMargins(0, 2, 0, 0);
    boolRow->setSpacing(8);
    m_configAutoDiscoverWirelessCheck = new QCheckBox(tr("Auto-discover wireless debugging devices (mDNS)"), card);
    m_configAutoDiscoverWirelessCheck->setProperty("checkCard", true);
    m_configAutoDiscoverWirelessCheck->setToolTip(tr("Takes effect immediately after saving."));
    m_configAutoDiscoverWirelessCheck->setCursor(Qt::PointingHandCursor);

    m_configRenderExpiredCheck = new QCheckBox(tr("Render expired video frames"), card);
    m_configRenderExpiredCheck->setProperty("checkCard", true);
    m_configRenderExpiredCheck->setCursor(Qt::PointingHandCursor);

    boolRow->addWidget(m_configAutoDiscoverWirelessCheck, 1);
    boolRow->addWidget(m_configRenderExpiredCheck, 1);
    cardOuterLayout->addLayout(boolRow);

    cardOuterLayout->addWidget(makeHorizontalDivider(card));

    // 底部操作栏
    auto *buttons = new QHBoxLayout();
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    m_openConfigDirBtn = new QPushButton(tr("Open Config Directory"), card);
    m_openKeymapDirBtn = new QPushButton(tr("Open Keymap Directory"), card);
    auto *saveButton = new QPushButton(tr("Save Configuration"), card);
    saveButton->setProperty("btnRole", "primary");
    m_openConfigDirBtn->setCursor(Qt::PointingHandCursor);
    m_openKeymapDirBtn->setCursor(Qt::PointingHandCursor);
    saveButton->setCursor(Qt::PointingHandCursor);
    buttons->addWidget(m_openConfigDirBtn);
    buttons->addWidget(m_openKeymapDirBtn);
    buttons->addStretch(1);
    buttons->addWidget(saveButton);
    cardOuterLayout->addLayout(buttons);

    contentLayout->addWidget(card);
    contentLayout->addStretch();
    scrollArea->setWidget(content);
    pageLayout->addWidget(scrollArea);

    connect(m_openConfigDirBtn, &QPushButton::clicked, this, [this] {
        openUserDirectory(Config::getInstance().getConfigDirectory());
    });
    connect(m_openKeymapDirBtn, &QPushButton::clicked, this, [this] {
        openUserDirectory(getKeyMapPath());
    });
    connect(saveButton, &QPushButton::clicked, this, &Dialog::saveAdvancedConfig);
    loadAdvancedConfig();
}

void Dialog::loadAdvancedConfig()
{
    Config &config = Config::getInstance();
    syncThemeButtons();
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

    const QString selectedTheme = (m_themeLightBtn && m_themeLightBtn->isChecked())
        ? QStringLiteral("light")
        : QStringLiteral("dark");

    QMap<QString, QVariant> values;
    values.insert("Theme", selectedTheme);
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
    ThemeManager::instance().applyTheme(selectedTheme);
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
    if (!m_displayModeBox || !m_advancedDisplayBody || !m_advancedDisplayCheck) {
        return;
    }
    const bool camera = ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA;
    const bool enabled = !camera && m_advancedDisplayCheck->isChecked();
    if (m_advancedDisplayCard) {
        m_advancedDisplayCard->setEnabled(!camera);
    }
    m_advancedDisplayBody->setEnabled(enabled);
    if (!enabled) {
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
    m_displayImePolicyBox->setEnabled(true);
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
        if (m_advancedDisplayCheck) {
            m_advancedDisplayCheck->setChecked(config.advancedDisplay);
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
        if (m_autoRefreshPill) {
            m_autoRefreshPill->blockSignals(true);
            m_autoRefreshPill->setChecked(ui->autoUpdatecheckBox->isChecked());
            m_autoRefreshPill->blockSignals(false);
        }
        updateDecodeModeHint();
        updatePresetConfigBtnStyle();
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
        if (m_advancedDisplayCheck) {
            config.advancedDisplay = m_advancedDisplayCheck->isChecked();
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
    updateAdvancedDisplayUi();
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
    if (!camera && m_advancedDisplayCheck && m_advancedDisplayCheck->isChecked()) {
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
        ++m_adbLogCount;
        updateAdbLogCountBadge();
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
    m_adbLogCount = 0;
    updateAdbLogCountBadge();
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
        updateTabTargetLabel();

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
    if (m_topStatusPill && WindowChrome::supportsUnifiedTitleBar()) {
        m_topStatusPill->setVisible(!simple);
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
    m_audioRunning = true;
    ui->startAudioBtn->setProperty("active", true);
    ThemeManager::repolish(ui->startAudioBtn);
    refreshThemeVisuals();
}

void Dialog::on_stopAudioBtn_clicked()
{
    m_audioOutput.stop();
    if (m_audioRunning) {
        m_audioRunning = false;
        ui->startAudioBtn->setProperty("active", false);
        ThemeManager::repolish(ui->startAudioBtn);
        refreshThemeVisuals();
    }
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

    // Always show Encoder Settings button: disabled for presets without tiers, primary blue when active
    updatePresetConfigBtnStyle();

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
    const ThemeTokens &t = ThemeManager::instance().tokens();

    if (m_deviceCountBadge) {
        m_deviceCountBadge->setText(tr("%1 devices").arg(total));
    }

    if (m_topStatusPill && m_topStatusBadge && m_topStatusDot) {
        const bool isMirroring = mirroring > 0;
        if (isMirroring) {
            m_topStatusBadge->setText(tr("%1 mirroring").arg(mirroring));
        } else if (total > 0) {
            m_topStatusBadge->setText(tr("%1 standby").arg(total));
        } else {
            m_topStatusBadge->setText(tr("0 devices online"));
        }
        m_topStatusPill->setProperty("statusTone", isMirroring ? "success" : "muted");
        ThemeManager::repolish(m_topStatusPill);
        ThemeManager::repolish(m_topStatusBadge);
        m_topStatusDot->setPixmap(makeStatusDotPixmap(isMirroring ? t.success : t.textDim));
    }
}

void Dialog::updateTabTargetLabel()
{
    if (!m_tabTargetLabel) {
        return;
    }
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        m_tabTargetLabel->setText(tr("Target: %1").arg(tr("No device connected")));
        return;
    }
    const QString nick = Config::getInstance().getNickName(serial).trimmed();
    m_tabTargetLabel->setText(tr("Target: %1").arg(nick.isEmpty() ? serial : nick));
}

void Dialog::updateDecodeModeHint()
{
    if (!m_decodeModeHintLabel) {
        return;
    }
#if defined(Q_OS_MACOS) && defined(__arm64__)
    const bool hwDecode = (ui->decodeModeBox->currentIndex() == 1);
    m_decodeModeHintLabel->setText(hwDecode
        ? tr("Apple Silicon HW Decode")
        : tr("FFmpeg Universal Decode"));
#else
    m_decodeModeHintLabel->setText(tr("FFmpeg Universal Decode"));
#endif
}

void Dialog::updatePresetConfigBtnStyle()
{
    const int idx = ui->codecModeBox->currentIndex();
    const bool hasTiers = (idx > 0 && idx - 1 < EncoderPresetRegistry::all().size()
                           && EncoderPresetRegistry::all().at(idx - 1).levelCount() >= 2);
    ui->presetConfigBtn->setVisible(true);
    ui->presetConfigBtn->setEnabled(hasTiers);

    const QVariant prevRole = ui->presetConfigBtn->property("btnRole");
    const QVariant nextRole = hasTiers ? QVariant(QStringLiteral("primary")) : QVariant();
    if (prevRole != nextRole) {
        ui->presetConfigBtn->setProperty("btnRole", nextRole);
        ThemeManager::repolish(ui->presetConfigBtn);
    }

    ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    const QColor iconColor = hasTiers ? QColor(QStringLiteral("#ffffff")) : t.textSub;
    ui->presetConfigBtn->setIcon(tm.icon(QStringLiteral("settings"), iconColor, 14));
    ui->presetConfigBtn->setIconSize(QSize(14, 14));
}

void Dialog::updateAdbLogCountBadge()
{
    if (m_adbLogCountBadge) {
        m_adbLogCountBadge->setText(tr("%1 lines").arg(m_adbLogCount));
    }
}

void Dialog::applySelectedTheme(const QString &theme)
{
    if (theme == ThemeManager::instance().themeName()) {
        syncThemeButtons();
        return;
    }
    if (!Config::getInstance().setTheme(theme)) {
        StyledMessageBox::warning(this, tr("Save failed"), tr("Unable to save config.ini."));
        syncThemeButtons();
        return;
    }
    ThemeManager::instance().applyTheme(theme);
}

void Dialog::syncThemeButtons()
{
    const bool isLight = !ThemeManager::instance().isDark();
    if (m_themeDarkBtn) {
        m_themeDarkBtn->blockSignals(true);
        m_themeDarkBtn->setChecked(!isLight);
        m_themeDarkBtn->blockSignals(false);
    }
    if (m_themeLightBtn) {
        m_themeLightBtn->blockSignals(true);
        m_themeLightBtn->setChecked(isLight);
        m_themeLightBtn->blockSignals(false);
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
    ui->stopAllServerBtn->setEnabled(anyMirroring);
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

    ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    ui->stopServerBtn->setIcon(tm.icon(QStringLiteral("stop"), curMirroring ? t.danger : t.text, 14));
    ui->stopServerBtn->setIconSize(QSize(14, 14));

    updateTabTargetLabel();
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
    if (m_deviceListPanel) {
        updateStatusBadges(m_deviceListPanel->totalDeviceCount(), m_deviceListPanel->mirroringDeviceCount());
    } else {
        updateStatusBadges(0, 0);
    }

    ui->usbConnectBtn->setIcon(tm.icon(QStringLiteral("usb"), QColor(QStringLiteral("#ffffff")), 15));
    ui->usbConnectBtn->setIconSize(QSize(15, 15));
    ui->wifiConnectBtn->setIcon(tm.icon(QStringLiteral("wifi"), t.text, 15));
    ui->wifiConnectBtn->setIconSize(QSize(15, 15));

    ui->startServerBtn->setIcon(tm.icon(QStringLiteral("play"), QColor(QStringLiteral("#ffffff")), 14));
    ui->startServerBtn->setIconSize(QSize(14, 14));
    const QString curSerial = ui->serialBox->currentText().trimmed();
    const bool curMirroring = !curSerial.isEmpty() && m_mirroringSerials.contains(curSerial);
    ui->stopServerBtn->setIcon(tm.icon(QStringLiteral("stop"), curMirroring ? t.danger : t.text, 14));
    ui->stopServerBtn->setIconSize(QSize(14, 14));
    ui->startAudioBtn->setIcon(tm.icon(QStringLiteral("volume"), m_audioRunning ? t.primary : t.text, 14));
    ui->startAudioBtn->setIconSize(QSize(14, 14));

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
            const QColor iconColor = m_tabButtons[i]->isChecked()
                ? QColor(QStringLiteral("#ffffff"))
                : t.textSub;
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
            m_adbMaximized ? t.primary : t.textSub, 14));
        m_adbMaximizeBtn->setIconSize(QSize(14, 14));
    }

    updatePresetConfigBtnStyle();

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
    if (m_openConfigDirBtn) {
        m_openConfigDirBtn->setIcon(tm.icon(QStringLiteral("folder"), t.textSub, 14));
        m_openConfigDirBtn->setIconSize(QSize(14, 14));
    }
    if (m_openKeymapDirBtn) {
        m_openKeymapDirBtn->setIcon(tm.icon(QStringLiteral("folder"), t.textSub, 14));
        m_openKeymapDirBtn->setIconSize(QSize(14, 14));
    }

    syncThemeButtons();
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

    m_adbSplitter->setHandleToolTip(m_adbCollapsed
        ? tr("Double-click to expand ADB panel")
        : tr("Drag to resize, double-click to toggle"));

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
        m_adbMaximizeBtn->setProperty("active", m_adbMaximized);
        ThemeManager::repolish(m_adbMaximizeBtn);
        const ThemeTokens &t = ThemeManager::instance().tokens();
        m_adbMaximizeBtn->setIcon(ThemeManager::instance().icon(
            m_adbMaximized ? QStringLiteral("restore") : QStringLiteral("maximize"),
            m_adbMaximized ? t.primary : t.textSub, 14));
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
