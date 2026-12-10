#include "devicelistpanel.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "thememanager.h"

namespace {

const int kMinPanelHeight = 160;
const int kMinStackHeight = 96;
const int kFilterDebounceMs = 40;
const int kShowHysteresisPx = 4;
const int kHideHysteresisPx = 8;

} // namespace

DeviceListPanel::DeviceListPanel(QWidget *parent)
    : QWidget(parent)
    , m_activeFilter(FilterAll)
    , m_updatingList(false)
    , m_filterContainer(nullptr)
    , m_searchBox(nullptr)
    , m_searchIconLabel(nullptr)
    , m_searchEdit(nullptr)
    , m_chipAll(nullptr)
    , m_chipMirroring(nullptr)
    , m_chipUsb(nullptr)
    , m_chipWireless(nullptr)
    , m_filterCountLabel(nullptr)
    , m_stack(nullptr)
    , m_emptyIconLabel(nullptr)
    , m_emptyRefreshBtn(nullptr)
    , m_listWidget(nullptr)
    , m_noMatchIconLabel(nullptr)
    , m_resetFilterBtn(nullptr)
    , m_filterDebounceTimer(new QTimer(this))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(kMinPanelHeight);

    m_filterDebounceTimer->setSingleShot(true);
    m_filterDebounceTimer->setInterval(kFilterDebounceMs);
    connect(m_filterDebounceTimer, &QTimer::timeout, this, &DeviceListPanel::updateFilterBarVisibility);

    setupUi();
    refreshTheme();
    applyFilterAndPopulate();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
            this, [this](ThemeMode) { refreshTheme(); });
}

void DeviceListPanel::setupUi()
{
    QVBoxLayout *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(6);

    // Auto-shown filter container (search + quick filter chips)
    m_filterContainer = new QWidget(this);
    QVBoxLayout *filterLayout = new QVBoxLayout(m_filterContainer);
    filterLayout->setContentsMargins(0, 0, 0, 0);
    filterLayout->setSpacing(5);

    // Prototype 1:1 search box wrapper: 14x14 centered icon + borderless QLineEdit
    m_searchBox = new QFrame(m_filterContainer);
    m_searchBox->setProperty("searchBox", true);
    m_searchBox->setProperty("focused", false);
    m_searchBox->setFixedHeight(26);
    QHBoxLayout *searchBoxLayout = new QHBoxLayout(m_searchBox);
    searchBoxLayout->setContentsMargins(8, 0, 6, 0);
    searchBoxLayout->setSpacing(6);

    m_searchIconLabel = new QLabel(m_searchBox);
    m_searchIconLabel->setFixedSize(14, 14);
    m_searchIconLabel->setAlignment(Qt::AlignCenter);

    m_searchEdit = new QLineEdit(m_searchBox);
    m_searchEdit->setProperty("borderless", true);
    m_searchEdit->setPlaceholderText(tr("Search device name / serial / IP..."));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->installEventFilter(this);

    searchBoxLayout->addWidget(m_searchIconLabel, 0, Qt::AlignVCenter);
    searchBoxLayout->addWidget(m_searchEdit, 1);
    filterLayout->addWidget(m_searchBox);

    QHBoxLayout *chipLayout = new QHBoxLayout();
    chipLayout->setContentsMargins(0, 0, 0, 0);
    chipLayout->setSpacing(4);

    auto makeChip = [this](const QString &label, FilterMode mode) {
        QPushButton *btn = new QPushButton(label, m_filterContainer);
        btn->setProperty("btnRole", QStringLiteral("chip"));
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, mode]() {
            setActiveFilter(mode);
        });
        return btn;
    };

    m_chipAll = makeChip(tr("All"), FilterAll);
    m_chipMirroring = makeChip(tr("Mirroring"), FilterMirroring);
    m_chipUsb = makeChip(QStringLiteral("USB"), FilterUsb);
    m_chipWireless = makeChip(tr("Wireless"), FilterWireless);

    m_filterCountLabel = new QLabel(QStringLiteral("0/0"), m_filterContainer);
    m_filterCountLabel->setProperty("textTone", QStringLiteral("dim"));
    QFont countFont = m_filterCountLabel->font();
    countFont.setFamily(QStringLiteral("SF Mono, Menlo, Consolas, monospace"));
    countFont.setPixelSize(11);
    m_filterCountLabel->setFont(countFont);

    chipLayout->addWidget(m_chipAll);
    chipLayout->addWidget(m_chipMirroring);
    chipLayout->addWidget(m_chipUsb);
    chipLayout->addWidget(m_chipWireless);
    chipLayout->addStretch(1);
    chipLayout->addWidget(m_filterCountLabel, 0, Qt::AlignVCenter);
    filterLayout->addLayout(chipLayout);

    m_filterContainer->setVisible(false);
    rootLayout->addWidget(m_filterContainer);

    // Main stack: Page 0 = empty, Page 1 = list, Page 2 = no filter match
    m_stack = new QStackedWidget(this);
    m_stack->setMinimumHeight(kMinStackHeight);
    m_stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Page 0: Empty state (0 devices)
    QWidget *emptyPage = new QWidget(m_stack);
    QVBoxLayout *emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->setContentsMargins(16, 20, 16, 20);
    emptyLayout->setSpacing(8);
    emptyLayout->addStretch(1);

    m_emptyIconLabel = new QLabel(emptyPage);
    m_emptyIconLabel->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_emptyIconLabel, 0, Qt::AlignHCenter);

    QLabel *emptyTitle = new QLabel(tr("No online devices detected"), emptyPage);
    emptyTitle->setProperty("sectionTitle", true);
    emptyTitle->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(emptyTitle);

    QLabel *emptyHint = new QLabel(
        tr("Connect via USB or enable Wireless Debugging (mDNS supported)"),
        emptyPage);
    emptyHint->setProperty("textTone", QStringLiteral("sub"));
    emptyHint->setWordWrap(true);
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(emptyHint);

    m_emptyRefreshBtn = new QPushButton(tr("Refresh Now"), emptyPage);
    m_emptyRefreshBtn->setMinimumWidth(104);
    connect(m_emptyRefreshBtn, &QPushButton::clicked, this, &DeviceListPanel::refreshRequested);
    emptyLayout->addSpacing(4);
    emptyLayout->addWidget(m_emptyRefreshBtn, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(1);
    m_stack->addWidget(emptyPage);

    // Page 1: Device card list
    m_listWidget = new QListWidget(m_stack);
    m_listWidget->setItemDelegate(new DeviceListDelegate(m_listWidget));
    m_listWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listWidget->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_listWidget->setMouseTracking(true);
    m_listWidget->setSpacing(0);
    m_listWidget->setFrameShape(QFrame::NoFrame);
    m_stack->addWidget(m_listWidget);

    // Page 2: Filter no-match state
    QWidget *noMatchPage = new QWidget(m_stack);
    QVBoxLayout *noMatchLayout = new QVBoxLayout(noMatchPage);
    noMatchLayout->setContentsMargins(16, 20, 16, 20);
    noMatchLayout->setSpacing(8);
    noMatchLayout->addStretch(1);

    m_noMatchIconLabel = new QLabel(noMatchPage);
    m_noMatchIconLabel->setAlignment(Qt::AlignCenter);
    noMatchLayout->addWidget(m_noMatchIconLabel, 0, Qt::AlignHCenter);

    QLabel *noMatchTitle = new QLabel(tr("No matching devices"), noMatchPage);
    noMatchTitle->setProperty("textTone", QStringLiteral("sub"));
    noMatchTitle->setAlignment(Qt::AlignCenter);
    noMatchLayout->addWidget(noMatchTitle);

    m_resetFilterBtn = new QPushButton(tr("Reset Filter"), noMatchPage);
    m_resetFilterBtn->setProperty("btnRole", QStringLiteral("ghost"));
    connect(m_resetFilterBtn, &QPushButton::clicked, this, [this]() {
        m_searchEdit->clear();
        setActiveFilter(FilterAll);
    });
    noMatchLayout->addWidget(m_resetFilterBtn, 0, Qt::AlignHCenter);
    noMatchLayout->addStretch(1);
    m_stack->addWidget(noMatchPage);

    rootLayout->addWidget(m_stack, 1);

    // Connections
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &) {
        applyFilterAndPopulate();
        scheduleFilterVisibilityCheck();
    });

    connect(m_listWidget, &QListWidget::currentItemChanged,
            this, [this](QListWidgetItem *current, QListWidgetItem *) {
        if (m_updatingList) {
            return;
        }
        if (!current || current->data(DeviceIsFooterRole).toBool()) {
            return;
        }
        const QString serial = current->data(DeviceSerialRole).toString();
        if (serial != m_selectedSerial) {
            m_selectedSerial = serial;
            emit currentDeviceChanged(m_selectedSerial);
        }
    });

    connect(m_listWidget, &QListWidget::itemDoubleClicked,
            this, [this](QListWidgetItem *item) {
        if (!item || item->data(DeviceIsFooterRole).toBool()) {
            return;
        }
        const QString serial = item->data(DeviceSerialRole).toString();
        if (!serial.isEmpty()) {
            emit deviceDoubleClicked(serial);
        }
    });

    updateChipStates();
}

void DeviceListPanel::setDevices(const QList<DeviceEntry> &devices)
{
    m_devices = devices;
    if (m_devices.isEmpty()) {
        m_searchEdit->blockSignals(true);
        m_searchEdit->clear();
        m_searchEdit->blockSignals(false);
        m_activeFilter = FilterAll;
        updateChipStates();
    }

    applyFilterAndPopulate();
    emitCounts();
    scheduleFilterVisibilityCheck();
}

void DeviceListPanel::setDeviceMirrorState(const QString &serial, bool mirroring, int fps)
{
    bool changed = false;
    bool mirrorCountChanged = false;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].serial == serial) {
            if (m_devices[i].mirroring != mirroring) {
                mirrorCountChanged = true;
                changed = true;
            }
            if (m_devices[i].fps != fps) {
                changed = true;
            }
            m_devices[i].mirroring = mirroring;
            m_devices[i].fps = fps;
            break;
        }
    }

    if (!changed) {
        return;
    }

    if (m_activeFilter == FilterMirroring) {
        applyFilterAndPopulate();
    } else {
        for (int i = 0; i < m_listWidget->count(); ++i) {
            QListWidgetItem *item = m_listWidget->item(i);
            if (item && !item->data(DeviceIsFooterRole).toBool()
                && item->data(DeviceSerialRole).toString() == serial) {
                item->setData(DeviceMirroringRole, mirroring);
                item->setData(DeviceFpsRole, fps);
                break;
            }
        }
        m_listWidget->viewport()->update();
    }

    if (mirrorCountChanged) {
        emitCounts();
    }
}

void DeviceListPanel::setDeviceNickName(const QString &serial, const QString &nickName)
{
    bool found = false;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].serial == serial) {
            m_devices[i].nickName = nickName;
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }

    if (!m_searchEdit->text().trimmed().isEmpty()) {
        applyFilterAndPopulate();
        return;
    }

    for (int i = 0; i < m_listWidget->count(); ++i) {
        QListWidgetItem *item = m_listWidget->item(i);
        if (item && !item->data(DeviceIsFooterRole).toBool()
            && item->data(DeviceSerialRole).toString() == serial) {
            item->setData(DeviceNickNameRole, nickName);
            break;
        }
    }
    m_listWidget->viewport()->update();
}

QString DeviceListPanel::selectedSerial() const
{
    return m_selectedSerial;
}

void DeviceListPanel::selectSerial(const QString &serial)
{
    if (serial.isEmpty() || serial == m_selectedSerial) {
        return;
    }

    for (int i = 0; i < m_listWidget->count(); ++i) {
        QListWidgetItem *item = m_listWidget->item(i);
        if (item && !item->data(DeviceIsFooterRole).toBool()
            && item->data(DeviceSerialRole).toString() == serial) {
            m_updatingList = true;
            m_listWidget->setCurrentItem(item);
            m_updatingList = false;
            if (m_selectedSerial != serial) {
                m_selectedSerial = serial;
                emit currentDeviceChanged(m_selectedSerial);
            }
            return;
        }
    }
}

int DeviceListPanel::totalDeviceCount() const
{
    return m_devices.size();
}

int DeviceListPanel::mirroringDeviceCount() const
{
    int count = 0;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices.at(i).mirroring) {
            ++count;
        }
    }
    return count;
}

QList<DeviceEntry> DeviceListPanel::devices() const
{
    return m_devices;
}

void DeviceListPanel::refreshTheme()
{
    ThemeManager &tm = ThemeManager::instance();
    const ThemeTokens &t = tm.tokens();

    if (m_searchIconLabel) {
        m_searchIconLabel->setPixmap(tm.pixmap(QStringLiteral("search"), t.textDim, QSize(13, 13)));
    }
    if (m_emptyIconLabel) {
        m_emptyIconLabel->setPixmap(tm.pixmap(QStringLiteral("smartphone-off"), t.textDim, QSize(32, 32)));
    }
    if (m_emptyRefreshBtn) {
        m_emptyRefreshBtn->setIcon(tm.icon(QStringLiteral("refresh"), t.text, 14));
    }
    if (m_noMatchIconLabel) {
        m_noMatchIconLabel->setPixmap(tm.pixmap(QStringLiteral("search"), t.textDim, QSize(26, 26)));
    }
    updateChipStates();
    if (m_listWidget) {
        m_listWidget->viewport()->update();
    }
}

void DeviceListPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    scheduleFilterVisibilityCheck();
}

bool DeviceListPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_searchEdit && m_searchBox && event) {
        if (event->type() == QEvent::FocusIn) {
            m_searchBox->setProperty("focused", true);
            ThemeManager::repolish(m_searchBox);
        } else if (event->type() == QEvent::FocusOut) {
            m_searchBox->setProperty("focused", false);
            ThemeManager::repolish(m_searchBox);
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool DeviceListPanel::hasActiveFilter() const
{
    return m_activeFilter != FilterAll || !m_searchEdit->text().trimmed().isEmpty();
}

bool DeviceListPanel::matchesFilter(const DeviceEntry &entry, const QString &query) const
{
    switch (m_activeFilter) {
    case FilterMirroring:
        if (!entry.mirroring) {
            return false;
        }
        break;
    case FilterUsb:
        if (entry.connType != DeviceConnType::Usb) {
            return false;
        }
        break;
    case FilterWireless:
        if (entry.connType == DeviceConnType::Usb) {
            return false;
        }
        break;
    case FilterAll:
    default:
        break;
    }

    if (query.isEmpty()) {
        return true;
    }

    return entry.serial.contains(query, Qt::CaseInsensitive)
        || entry.nickName.contains(query, Qt::CaseInsensitive);
}

void DeviceListPanel::applyFilterAndPopulate()
{
    const QString prevSelected = m_selectedSerial;
    m_updatingList = true;
    const int savedScrollPos = (m_listWidget && m_listWidget->verticalScrollBar())
        ? m_listWidget->verticalScrollBar()->value()
        : 0;
    m_listWidget->clear();

    if (m_devices.isEmpty()) {
        m_selectedSerial.clear();
        if (m_filterCountLabel) {
            m_filterCountLabel->setText(QStringLiteral("0/0"));
        }
        m_stack->setCurrentIndex(0);
        m_updatingList = false;
        if (m_selectedSerial != prevSelected) {
            emit currentDeviceChanged(m_selectedSerial);
        }
        return;
    }

    const QString query = m_searchEdit->text().trimmed();
    QList<DeviceEntry> filtered;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (matchesFilter(m_devices.at(i), query)) {
            filtered.append(m_devices.at(i));
        }
    }

    if (m_filterCountLabel) {
        m_filterCountLabel->setText(QStringLiteral("%1/%2").arg(filtered.size()).arg(m_devices.size()));
    }

    if (filtered.isEmpty()) {
        if (!m_selectedSerial.isEmpty()) {
            bool stillOnline = false;
            for (int i = 0; i < m_devices.size(); ++i) {
                if (m_devices.at(i).serial == m_selectedSerial) {
                    stillOnline = true;
                    break;
                }
            }
            if (!stillOnline) {
                m_selectedSerial.clear();
            }
        }
        m_stack->setCurrentIndex(2);
        m_updatingList = false;
        if (m_selectedSerial != prevSelected) {
            emit currentDeviceChanged(m_selectedSerial);
        }
        return;
    }

    QListWidgetItem *selectedItem = nullptr;
    for (int i = 0; i < filtered.size(); ++i) {
        const DeviceEntry &entry = filtered.at(i);
        QListWidgetItem *item = new QListWidgetItem(m_listWidget);
        item->setData(DeviceSerialRole, entry.serial);
        item->setData(DeviceNickNameRole, entry.nickName);
        item->setData(DeviceConnTypeRole, static_cast<int>(entry.connType));
        item->setData(DeviceMirroringRole, entry.mirroring);
        item->setData(DeviceFpsRole, entry.fps);
        item->setData(DeviceIsFooterRole, false);
        item->setSizeHint(QSize(0, DeviceListDelegate::cardRowHeight()));

        if (!m_selectedSerial.isEmpty() && entry.serial == m_selectedSerial) {
            selectedItem = item;
        }
    }

    // Persistent footer hint row
    QListWidgetItem *footerItem = new QListWidgetItem(m_listWidget);
    footerItem->setData(DeviceIsFooterRole, true);
    footerItem->setFlags(Qt::NoItemFlags);
    footerItem->setSizeHint(QSize(0, DeviceListDelegate::footerRowHeight()));

    if (!selectedItem && m_listWidget->count() > 1) {
        selectedItem = m_listWidget->item(0);
    }

    if (selectedItem) {
        m_listWidget->setCurrentItem(selectedItem);
        m_selectedSerial = selectedItem->data(DeviceSerialRole).toString();
    } else {
        m_selectedSerial.clear();
    }

    m_stack->setCurrentIndex(1);
    updateFooterItemText();
    if (m_listWidget->verticalScrollBar()) {
        m_listWidget->verticalScrollBar()->setValue(
            qMin(savedScrollPos, m_listWidget->verticalScrollBar()->maximum()));
    }
    m_updatingList = false;
    if (m_selectedSerial != prevSelected) {
        emit currentDeviceChanged(m_selectedSerial);
    }
}

void DeviceListPanel::updateFooterItemText()
{
    if (!m_listWidget || m_listWidget->count() == 0) {
        return;
    }
    QListWidgetItem *lastItem = m_listWidget->item(m_listWidget->count() - 1);
    if (!lastItem || !lastItem->data(DeviceIsFooterRole).toBool()) {
        return;
    }

    const bool filterOrScrollMode = m_filterContainer->isVisible() || hasActiveFilter();
    const QString text = filterOrScrollMode
        ? tr("— No more devices · Double-click to mirror —")
        : tr("— Double-click a device to mirror —");
    lastItem->setData(Qt::DisplayRole, text);
}

void DeviceListPanel::scheduleFilterVisibilityCheck()
{
    m_filterDebounceTimer->start();
}

void DeviceListPanel::updateFilterBarVisibility()
{
    if (m_devices.isEmpty()) {
        if (m_filterContainer->isVisible()) {
            m_filterContainer->setVisible(false);
        }
        return;
    }

    const bool currentlyVisible = m_filterContainer->isVisible();
    bool shouldShow = currentlyVisible;

    if (hasActiveFilter()) {
        shouldShow = true;
    } else {
        const int layoutSpacing = layout() ? layout()->spacing() : 6;
        const int filterHeight = m_filterContainer->sizeHint().height();
        const int availableWithoutFilter = m_stack->height()
            + (currentlyVisible ? (filterHeight + layoutSpacing) : 0);

        if (availableWithoutFilter > 0) {
            const int totalCardsHeight = m_devices.size() * DeviceListDelegate::cardRowHeight()
                + DeviceListDelegate::footerRowHeight() + 4;
            if (!currentlyVisible) {
                shouldShow = (totalCardsHeight > availableWithoutFilter + kShowHysteresisPx);
            } else {
                shouldShow = (totalCardsHeight > availableWithoutFilter - kHideHysteresisPx);
            }
        }
    }

    if (shouldShow != currentlyVisible) {
        m_filterContainer->setVisible(shouldShow);
    }
    updateFooterItemText();
}

void DeviceListPanel::setActiveFilter(FilterMode mode)
{
    if (m_activeFilter == mode) {
        return;
    }
    m_activeFilter = mode;
    updateChipStates();
    applyFilterAndPopulate();
    scheduleFilterVisibilityCheck();
}

void DeviceListPanel::updateChipStates()
{
    auto applyChip = [](QPushButton *btn, bool active) {
        if (!btn) {
            return;
        }
        btn->setProperty("active", active);
        ThemeManager::repolish(btn);
    };

    applyChip(m_chipAll, m_activeFilter == FilterAll);
    applyChip(m_chipMirroring, m_activeFilter == FilterMirroring);
    applyChip(m_chipUsb, m_activeFilter == FilterUsb);
    applyChip(m_chipWireless, m_activeFilter == FilterWireless);
}

void DeviceListPanel::emitCounts()
{
    emit countsChanged(totalDeviceCount(), mirroringDeviceCount());
}
