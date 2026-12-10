#include "presetconfigdialog.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

#include "thememanager.h"
#include "windowchrome.h"

PresetConfigDialog::PresetConfigDialog(const EncoderPreset &preset, QWidget *parent)
    : QDialog(parent)
    , m_preset(preset)
    , m_levelBox(nullptr)
{
    setWindowTitle(preset.displayName + QStringLiteral(" ") + tr("Settings"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumWidth(440);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(16, 16, 16, 16);
    mainLayout->setSpacing(12);

    // Warning banner
    auto *warningLabel = new QLabel(preset.warning, this);
    warningLabel->setWordWrap(true);
    warningLabel->setProperty("bannerTone", QStringLiteral("warning"));
    mainLayout->addWidget(warningLabel);

    // --- Encoder level card ---
    auto *levelCard = new QFrame(this);
    levelCard->setProperty("card", true);
    auto *cardLayout = new QVBoxLayout(levelCard);
    cardLayout->setContentsMargins(14, 12, 14, 12);
    cardLayout->setSpacing(10);

    auto *cardTitle = new QLabel(tr("Encoding Optimization Level"), levelCard);
    cardTitle->setProperty("sectionTitle", true);
    cardLayout->addWidget(cardTitle);

    auto *profileRow = new QHBoxLayout();
    profileRow->setContentsMargins(0, 0, 0, 0);
    profileRow->setSpacing(10);

    auto *levelLabel = new QLabel(tr("Profile:"), levelCard);
    levelLabel->setProperty("textTone", QStringLiteral("sub"));
    m_levelBox = new QComboBox(levelCard);
    ThemeManager::polishComboBox(m_levelBox);

    for (int i = 0; i < preset.levelCount(); ++i) {
        const EncoderPresetLevel &level = preset.levels.at(i);
        m_levelBox->addItem(level.label);
        m_levelBox->setItemData(i, level.tooltip, Qt::ToolTipRole);
    }
    m_levelBox->setCurrentIndex(m_selectedLevel);

    profileRow->addWidget(levelLabel);
    profileRow->addWidget(m_levelBox, 1);
    cardLayout->addLayout(profileRow);

    auto *descBox = new QFrame(levelCard);
    descBox->setProperty("cardSurface", QStringLiteral("secondary"));
    auto *descLayout = new QVBoxLayout(descBox);
    descLayout->setContentsMargins(10, 8, 10, 8);
    descLayout->setSpacing(0);

    auto *levelDesc = new QLabel(descBox);
    levelDesc->setWordWrap(true);
    levelDesc->setProperty("textTone", QStringLiteral("sub"));
    descLayout->addWidget(levelDesc);
    cardLayout->addWidget(descBox);

    auto updateLevelDesc = [this, levelDesc](int idx) {
        if (idx >= 0 && idx < m_preset.levelCount()) {
            levelDesc->setText(m_preset.levels.at(idx).description);
        } else {
            levelDesc->clear();
        }
    };
    updateLevelDesc(m_levelBox->currentIndex());
    connect(m_levelBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, updateLevelDesc](int idx) {
        m_selectedLevel = idx;
        updateLevelDesc(idx);
        emit levelChanged(idx);
    });

    mainLayout->addWidget(levelCard);

    // --- Close button ---
    auto *footerLayout = new QHBoxLayout();
    footerLayout->setContentsMargins(0, 2, 0, 0);
    footerLayout->setSpacing(8);
    footerLayout->addStretch(1);

    auto *closeBtn = new QPushButton(tr("Close"), this);
    closeBtn->setProperty("btnRole", QStringLiteral("primary"));
    closeBtn->setMinimumWidth(88);
    closeBtn->setMinimumHeight(28);
    closeBtn->setDefault(true);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    footerLayout->addWidget(closeBtn);
    mainLayout->addLayout(footerLayout);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this](ThemeMode) {
        if (m_chromeApplied) {
            WindowChrome::updateTheme(this, ThemeManager::instance().isDark());
        }
    });
}

void PresetConfigDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (!m_chromeApplied) {
        m_chromeApplied = true;
        WindowChrome::applyWindowChrome(this, ThemeManager::instance().isDark(), false);
    }
}

void PresetConfigDialog::setLevel(int level)
{
    if (level >= 0 && level < m_preset.levelCount()) {
        m_selectedLevel = level;
        m_levelBox->setCurrentIndex(level);
    }
}
