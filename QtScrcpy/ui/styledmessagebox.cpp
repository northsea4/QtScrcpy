#include "styledmessagebox.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

#include "thememanager.h"
#include "windowchrome.h"

namespace {

bool isPrimaryAction(QMessageBox::StandardButton btn)
{
    return btn == QMessageBox::Ok
        || btn == QMessageBox::Yes
        || btn == QMessageBox::Save
        || btn == QMessageBox::Apply
        || btn == QMessageBox::Retry;
}

bool isRejectAction(QMessageBox::StandardButton btn)
{
    return btn == QMessageBox::Cancel
        || btn == QMessageBox::No
        || btn == QMessageBox::Close
        || btn == QMessageBox::Abort
        || btn == QMessageBox::Discard;
}

} // namespace

StyledMessageBox::StyledMessageBox(
    IconType iconType,
    const QString &windowTitle,
    const QString &heading,
    const QString &body,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton,
    QWidget *parent)
    : QDialog(parent)
    , m_iconType(iconType)
    , m_iconBadgeLabel(nullptr)
    , m_clickedButton(QMessageBox::NoButton)
    , m_chromeApplied(false)
{
    setWindowTitle(windowTitle);
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);
    setProperty("styledMessageBox", true);
    setMinimumWidth(380);
    setMaximumWidth(520);

    QVBoxLayout *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Content area (no QLabel borders, clean icon badge + heading + body)
    QWidget *contentWidget = new QWidget(this);
    contentWidget->setProperty("msgContent", true);
    QHBoxLayout *contentLayout = new QHBoxLayout(contentWidget);
    contentLayout->setContentsMargins(20, 20, 20, 20);
    contentLayout->setSpacing(14);
    contentLayout->setAlignment(Qt::AlignTop);

    m_iconBadgeLabel = new QLabel(contentWidget);
    m_iconBadgeLabel->setFixedSize(36, 36);
    m_iconBadgeLabel->setAlignment(Qt::AlignCenter);
    m_iconBadgeLabel->setProperty("msgIconBadge", true);
    switch (m_iconType) {
    case Information:
    case Question:
        m_iconBadgeLabel->setProperty("badgeTone", QStringLiteral("primary"));
        break;
    case Warning:
        m_iconBadgeLabel->setProperty("badgeTone", QStringLiteral("warning"));
        break;
    case Critical:
        m_iconBadgeLabel->setProperty("badgeTone", QStringLiteral("danger"));
        break;
    }

    QWidget *textContainer = new QWidget(contentWidget);
    QVBoxLayout *textLayout = new QVBoxLayout(textContainer);
    textLayout->setContentsMargins(0, 1, 0, 0);
    textLayout->setSpacing(6);

    if (!heading.isEmpty()) {
        QLabel *headingLabel = new QLabel(heading, textContainer);
        headingLabel->setProperty("msgTitle", true);
        headingLabel->setWordWrap(true);
        headingLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        textLayout->addWidget(headingLabel);
    }

    if (!body.isEmpty()) {
        QLabel *bodyLabel = new QLabel(body, textContainer);
        bodyLabel->setProperty("msgBody", true);
        bodyLabel->setWordWrap(true);
        bodyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        textLayout->addWidget(bodyLabel);
    }

    contentLayout->addWidget(m_iconBadgeLabel, 0, Qt::AlignTop);
    contentLayout->addWidget(textContainer, 1);
    rootLayout->addWidget(contentWidget);

    // Footer action bar
    QWidget *footerWidget = new QWidget(this);
    footerWidget->setProperty("msgFooter", true);
    QHBoxLayout *footerLayout = new QHBoxLayout(footerWidget);
    footerLayout->setContentsMargins(16, 12, 16, 12);
    footerLayout->setSpacing(8);
    footerLayout->addStretch(1);

    if (buttons == QMessageBox::NoButton) {
        buttons = QMessageBox::Ok;
    }

    const QList<QMessageBox::StandardButton> orderedButtons = {
        QMessageBox::Discard,
        QMessageBox::No,
        QMessageBox::Cancel,
        QMessageBox::Abort,
        QMessageBox::Close,
        QMessageBox::Retry,
        QMessageBox::Apply,
        QMessageBox::Save,
        QMessageBox::Yes,
        QMessageBox::Ok
    };

    QList<QMessageBox::StandardButton> activeButtons;
    for (int i = 0; i < orderedButtons.size(); ++i) {
        const QMessageBox::StandardButton sb = orderedButtons.at(i);
        if (buttons.testFlag(sb)) {
            activeButtons.append(sb);
        }
    }
    if (activeButtons.isEmpty()) {
        activeButtons.append(QMessageBox::Ok);
    }

    QPushButton *defaultPushBtn = nullptr;
    for (int i = 0; i < activeButtons.size(); ++i) {
        const QMessageBox::StandardButton sb = activeButtons.at(i);
        QPushButton *btn = new QPushButton(buttonText(sb), footerWidget);
        btn->setMinimumWidth(76);
        btn->setMinimumHeight(28);

        if (m_iconType == Critical && activeButtons.size() == 1) {
            btn->setProperty("btnRole", QStringLiteral("danger"));
        } else if (isPrimaryAction(sb)) {
            btn->setProperty("btnRole", QStringLiteral("primary"));
        }

        connect(btn, &QPushButton::clicked, this, [this, sb]() {
            m_clickedButton = sb;
            if (isRejectAction(sb)) {
                reject();
            } else {
                accept();
            }
        });

        if (defaultButton == sb || (defaultButton == QMessageBox::NoButton && isPrimaryAction(sb))) {
            defaultPushBtn = btn;
        }
        footerLayout->addWidget(btn);
    }

    if (!defaultPushBtn && footerLayout->count() > 1) {
        defaultPushBtn = qobject_cast<QPushButton *>(footerLayout->itemAt(footerLayout->count() - 1)->widget());
    }
    if (defaultPushBtn) {
        defaultPushBtn->setDefault(true);
        defaultPushBtn->setFocus();
    }

    rootLayout->addWidget(footerWidget);

    updateThemeVisuals();
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
            this, [this](ThemeMode) { updateThemeVisuals(); });

    adjustSize();
}

QMessageBox::StandardButton StyledMessageBox::clickedStandardButton() const
{
    return m_clickedButton;
}

void StyledMessageBox::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (!m_chromeApplied) {
        m_chromeApplied = true;
        WindowChrome::applyWindowChrome(this, ThemeManager::instance().isDark(), false);
    }
}

void StyledMessageBox::updateThemeVisuals()
{
    const ThemeTokens &t = ThemeManager::instance().tokens();
    QString iconName = QStringLiteral("status-info");
    QColor iconColor = t.primary;

    switch (m_iconType) {
    case Information:
        iconName = QStringLiteral("status-info");
        iconColor = t.primary;
        break;
    case Warning:
        iconName = QStringLiteral("status-warning");
        iconColor = t.warning;
        break;
    case Critical:
        iconName = QStringLiteral("status-error");
        iconColor = t.danger;
        break;
    case Question:
        iconName = QStringLiteral("status-question");
        iconColor = t.primary;
        break;
    }

    if (m_iconBadgeLabel) {
        m_iconBadgeLabel->setPixmap(ThemeManager::instance().pixmap(iconName, iconColor, QSize(20, 20)));
        ThemeManager::repolish(m_iconBadgeLabel);
    }
    if (m_chromeApplied) {
        WindowChrome::updateTheme(this, ThemeManager::instance().isDark());
    }
}

QString StyledMessageBox::buttonText(QMessageBox::StandardButton button) const
{
    switch (button) {
    case QMessageBox::Ok:
        return tr("OK");
    case QMessageBox::Cancel:
        return tr("Cancel");
    case QMessageBox::Yes:
        return tr("Yes");
    case QMessageBox::No:
        return tr("No");
    case QMessageBox::Close:
        return tr("Close");
    case QMessageBox::Save:
        return tr("Save");
    case QMessageBox::Discard:
        return tr("Discard");
    case QMessageBox::Apply:
        return tr("Apply");
    case QMessageBox::Retry:
        return tr("Retry");
    case QMessageBox::Abort:
        return tr("Abort");
    default:
        return tr("OK");
    }
}

QMessageBox::StandardButton StyledMessageBox::execMessage(
    QWidget *parent,
    IconType iconType,
    const QString &windowTitle,
    const QString &heading,
    const QString &body,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton)
{
    StyledMessageBox dlg(iconType, windowTitle, heading, body, buttons, defaultButton, parent);
    dlg.exec();
    if (dlg.clickedStandardButton() != QMessageBox::NoButton) {
        return dlg.clickedStandardButton();
    }
    if (buttons.testFlag(QMessageBox::Cancel)) {
        return QMessageBox::Cancel;
    }
    if (buttons.testFlag(QMessageBox::No)) {
        return QMessageBox::No;
    }
    if (buttons.testFlag(QMessageBox::Close)) {
        return QMessageBox::Close;
    }
    return QMessageBox::NoButton;
}

QMessageBox::StandardButton StyledMessageBox::information(
    QWidget *parent,
    const QString &title,
    const QString &text,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton)
{
    return execMessage(parent, Information, title, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton StyledMessageBox::warning(
    QWidget *parent,
    const QString &title,
    const QString &text,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton)
{
    return execMessage(parent, Warning, title, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton StyledMessageBox::critical(
    QWidget *parent,
    const QString &title,
    const QString &text,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton)
{
    return execMessage(parent, Critical, title, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton StyledMessageBox::question(
    QWidget *parent,
    const QString &title,
    const QString &text,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton)
{
    return execMessage(parent, Question, title, title, text, buttons, defaultButton);
}
