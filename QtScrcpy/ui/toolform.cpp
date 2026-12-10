#include <QDebug>
#include <QHideEvent>
#include <QMouseEvent>
#include <QShowEvent>

#include "thememanager.h"
#include "toolform.h"
#include "ui_toolform.h"
#include "videoform.h"
#include "../groupcontroller/groupcontroller.h"

ToolForm::ToolForm(QWidget *adsorbWidget, AdsorbPositions adsorbPos) : MagneticWidget(adsorbWidget, adsorbPos), ui(new Ui::ToolForm)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);

    initStyle();
    updateGroupControl();
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this](ThemeMode) {
        refreshTheme();
    });
}

ToolForm::~ToolForm()
{
    delete ui;
}

void ToolForm::setSerial(const QString &serial)
{
    m_serial = serial;
    updateCameraMode();
}

bool ToolForm::isHost()
{
    return m_isHost;
}

void ToolForm::updateCameraMode()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    const bool camera = device && device->isCameraMode();

    ui->groupControlBtn->setVisible(!camera);
    ui->expandNotifyBtn->setVisible(!camera);
    ui->expandSettingsBtn->setVisible(!camera);
    ui->rotateBtn->setVisible(!camera);
    ui->touchBtn->setVisible(!camera);
    ui->openScreenBtn->setVisible(!camera);
    ui->closeScreenBtn->setVisible(!camera);
    ui->powerBtn->setVisible(!camera);
    ui->volumeUpBtn->setVisible(!camera);
    ui->volumeDownBtn->setVisible(!camera);
    ui->appSwitchBtn->setVisible(!camera);
    ui->menuBtn->setVisible(!camera);
    ui->homeBtn->setVisible(!camera);
    ui->returnBtn->setVisible(!camera);
    ui->clipboardBtn->setVisible(!camera);
    ui->dividerMid->setVisible(!camera);
    ui->dividerBottom->setVisible(!camera);
    ui->cameraTorchBtn->setVisible(camera);
    ui->cameraZoomOutBtn->setVisible(camera);
    ui->cameraZoomInBtn->setVisible(camera);

    adjustSize();
}

void ToolForm::initStyle()
{
    ui->toolCardFrame->setProperty("card", true);
    ui->dragGrip->setProperty("cardSurface", QStringLiteral("secondary"));
    ui->dividerTop->setProperty("divider", true);
    ui->dividerMid->setProperty("divider", true);
    ui->dividerBottom->setProperty("divider", true);

    QPushButton *const buttons[] = {
        ui->groupControlBtn,
        ui->fullScreenBtn,
        ui->expandNotifyBtn,
        ui->expandSettingsBtn,
        ui->rotateBtn,
        ui->touchBtn,
        ui->openScreenBtn,
        ui->closeScreenBtn,
        ui->powerBtn,
        ui->volumeUpBtn,
        ui->volumeDownBtn,
        ui->screenShotBtn,
        ui->clipboardBtn,
        ui->appSwitchBtn,
        ui->menuBtn,
        ui->homeBtn,
        ui->returnBtn,
        ui->cameraTorchBtn,
        ui->cameraZoomOutBtn,
        ui->cameraZoomInBtn
    };
    for (QPushButton *btn : buttons) {
        btn->setProperty("btnRole", QStringLiteral("tool"));
        btn->setFixedSize(28, 28);
        btn->setIconSize(QSize(16, 16));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
    }

    refreshTheme();
    adjustSize();
}

void ToolForm::refreshTheme()
{
    const ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    const int iconPx = 16;

    ui->fullScreenBtn->setIcon(tm.icon(QStringLiteral("fullscreen"), t.text, iconPx));
    ui->expandNotifyBtn->setIcon(tm.icon(QStringLiteral("notify"), t.text, iconPx));
    ui->expandSettingsBtn->setIcon(tm.icon(QStringLiteral("settings"), t.text, iconPx));
    ui->rotateBtn->setIcon(tm.icon(QStringLiteral("rotate"), t.text, iconPx));
    ui->openScreenBtn->setIcon(tm.icon(QStringLiteral("screen-on"), t.text, iconPx));
    ui->closeScreenBtn->setIcon(tm.icon(QStringLiteral("screen-off"), t.text, iconPx));
    ui->powerBtn->setIcon(tm.icon(QStringLiteral("power"), t.danger, iconPx));
    ui->volumeUpBtn->setIcon(tm.icon(QStringLiteral("volume-up"), t.text, iconPx));
    ui->volumeDownBtn->setIcon(tm.icon(QStringLiteral("volume-down"), t.text, iconPx));
    ui->screenShotBtn->setIcon(tm.icon(QStringLiteral("screenshot"), t.text, iconPx));
    ui->clipboardBtn->setIcon(tm.icon(QStringLiteral("clipboard"), t.text, iconPx));
    ui->appSwitchBtn->setIcon(tm.icon(QStringLiteral("apps"), t.text, iconPx));
    ui->menuBtn->setIcon(tm.icon(QStringLiteral("menu"), t.text, iconPx));
    ui->homeBtn->setIcon(tm.icon(QStringLiteral("home"), t.text, iconPx));
    ui->returnBtn->setIcon(tm.icon(QStringLiteral("back"), t.text, iconPx));
    ui->cameraZoomOutBtn->setIcon(tm.icon(QStringLiteral("zoom-out"), t.text, iconPx));
    ui->cameraZoomInBtn->setIcon(tm.icon(QStringLiteral("zoom-in"), t.text, iconPx));

    ui->groupControlBtn->setProperty("active", m_isHost);
    ui->groupControlBtn->setIcon(tm.icon(QStringLiteral("group-control"), m_isHost ? t.danger : t.success, iconPx));
    ThemeManager::repolish(ui->groupControlBtn);

    updateTouchState();
    updateCameraTorchState();

    ThemeManager::repolish(ui->toolCardFrame);
    ThemeManager::repolish(ui->dragGrip);
    ThemeManager::repolish(ui->dividerTop);
    ThemeManager::repolish(ui->dividerMid);
    ThemeManager::repolish(ui->dividerBottom);
}

void ToolForm::updateTouchState()
{
    const ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    ui->touchBtn->setProperty("active", m_showTouch);
    ui->touchBtn->setIcon(tm.icon(QStringLiteral("touch"), m_showTouch ? t.primary : t.text, 16));
    ThemeManager::repolish(ui->touchBtn);
}

void ToolForm::updateCameraTorchState()
{
    const ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    ui->cameraTorchBtn->setProperty("active", m_cameraTorch);
    ui->cameraTorchBtn->setIcon(tm.icon(QStringLiteral("torch"), m_cameraTorch ? t.warning : t.text, 16));
    ThemeManager::repolish(ui->cameraTorchBtn);
}

void ToolForm::updateGroupControl()
{
    const ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();
    ui->groupControlBtn->setProperty("active", m_isHost);
    ui->groupControlBtn->setIcon(tm.icon(QStringLiteral("group-control"), m_isHost ? t.danger : t.success, 16));
    ThemeManager::repolish(ui->groupControlBtn);

    GroupController::instance().updateDeviceState(m_serial);
}

void ToolForm::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        m_dragPosition = event->globalPos() - frameGeometry().topLeft();
#else
        m_dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
#endif
        event->accept();
    }
}

void ToolForm::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event)
}

void ToolForm::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton) {
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        move(event->globalPos() - m_dragPosition);
#else
        move(event->globalPosition().toPoint() - m_dragPosition);
#endif
        event->accept();
    }
}

void ToolForm::showEvent(QShowEvent *event)
{
    Q_UNUSED(event)
    qDebug() << "show event";
}

void ToolForm::hideEvent(QHideEvent *event)
{
    Q_UNUSED(event)
    qDebug() << "hide event";
}

void ToolForm::on_fullScreenBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }

    dynamic_cast<VideoForm*>(parent())->switchFullScreen();
}

void ToolForm::on_returnBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postGoBack();
}

void ToolForm::on_homeBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postGoHome();
}

void ToolForm::on_menuBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postGoMenu();
}

void ToolForm::on_appSwitchBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postAppSwitch();
}

void ToolForm::on_powerBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postPower();
}

void ToolForm::on_screenShotBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->screenshot();
}

void ToolForm::on_volumeUpBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postVolumeUp();
}

void ToolForm::on_volumeDownBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->postVolumeDown();
}

void ToolForm::on_closeScreenBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->setDisplayPower(false);
}

void ToolForm::on_expandNotifyBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->expandNotificationPanel();
}

void ToolForm::on_expandSettingsBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device) {
        device->expandSettingsPanel();
    }
}

void ToolForm::on_rotateBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device) {
        device->rotateDevice();
    }
}

void ToolForm::on_touchBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }

    m_showTouch = !m_showTouch;
    device->showTouch(m_showTouch);
    updateTouchState();
}

void ToolForm::on_cameraTorchBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device || !device->isCameraMode()) {
        return;
    }
    m_cameraTorch = !m_cameraTorch;
    device->setCameraTorch(m_cameraTorch);
    updateCameraTorchState();
}

void ToolForm::on_cameraZoomOutBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device && device->isCameraMode()) {
        device->cameraZoomOut();
    }
}

void ToolForm::on_cameraZoomInBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device && device->isCameraMode()) {
        device->cameraZoomIn();
    }
}

void ToolForm::on_groupControlBtn_clicked()
{
    m_isHost = !m_isHost;
    updateGroupControl();
}

void ToolForm::on_openScreenBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->setDisplayPower(true);
}

void ToolForm::on_clipboardBtn_clicked()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    device->requestDeviceClipboard();
}