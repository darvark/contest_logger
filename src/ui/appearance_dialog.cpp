// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/ui/appearance_dialog.h"
#include "logger/ui/main_window.h"

#include <QColorDialog>
#include <QDebug>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

namespace logger {
namespace {

void paintColorSwatch(QFrame *swatch, const QColor &color)
{
    swatch->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,%4); border: 1px solid gray;")
                             .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha()));
}

} // namespace

AppearanceDialog::AppearanceDialog(MainWindow &window, const QString &panelId, QWidget *parent)
    : QDialog(parent), m_window(window), m_committed(window.appearanceOverrides()),
      m_draft(m_committed)
{
    setObjectName(QStringLiteral("appearanceDialog"));
    setWindowTitle(tr("Window appearance"));
    resize(QSize(860, 680).boundedTo(screen()->availableGeometry().size()));
    auto *layout = new QVBoxLayout(this);
    auto *description = new QLabel(
        tr("Changes preview immediately. Apply saves them; Cancel restores the last saved appearance."), this);
    description->setObjectName(QStringLiteral("appearanceDescription"));
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *content = new QHBoxLayout;
    m_panels = new QListWidget(this);
    m_panels->setObjectName(QStringLiteral("appearancePanelList"));
    m_panels->setMinimumWidth(180);
    m_panels->setMaximumWidth(260);
    content->addWidget(m_panels);
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    content->addWidget(m_scroll, 1);
    layout->addLayout(content, 1);
    m_warning = new QPlainTextEdit(this);
    m_warning->setObjectName(QStringLiteral("appearanceWarnings"));
    m_warning->setReadOnly(true);
    m_warning->setMaximumHeight(100);
    layout->addWidget(m_warning);
    m_error = new QLabel(this);
    m_error->setObjectName(QStringLiteral("appearanceError"));
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setStyleSheet(QStringLiteral("color: #c62828;"));
    layout->addWidget(m_error);
    m_buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    m_buttons->setObjectName(QStringLiteral("appearanceButtons"));
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    m_buttons->button(QDialogButtonBox::Apply)->setText(tr("Apply"));
    m_buttons->button(QDialogButtonBox::Apply)->setAutoDefault(false);
    m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    auto *resetPanel = m_buttons->addButton(tr("Defaults for panel"), QDialogButtonBox::ResetRole);
    resetPanel->setObjectName(QStringLiteral("appearanceResetPanel"));
    resetPanel->setAutoDefault(false);
    auto *resetAll = m_buttons->addButton(tr("Defaults for all"), QDialogButtonBox::ResetRole);
    resetAll->setObjectName(QStringLiteral("appearanceResetAll"));
    resetAll->setAutoDefault(false);
    layout->addWidget(m_buttons);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &AppearanceDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &AppearanceDialog::reject);
    connect(m_buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked,
            this, [this] { save(); });
    connect(resetPanel, &QPushButton::clicked, this, [this] {
        m_draft.remove(currentPanelId());
        m_invalidColors.clear();
        rebuildControls();
        preview();
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        m_draft.clear();
        m_invalidColors.clear();
        rebuildControls();
        preview();
    });
    rebuildPanelList();
    connect(m_panels, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_invalidColors.isEmpty()) {
            const QSignalBlocker blocker(m_panels);
            m_panels->setCurrentRow(m_currentRow);
            showError(tr("Correct invalid colors before changing panels."));
            return;
        }
        m_currentRow = row;
        rebuildControls();
    });
    selectPanel(panelId);
    rebuildControls();
}

QString AppearanceDialog::currentPanelId() const
{
    return m_panels->item(m_currentRow)->data(Qt::UserRole).toString();
}

const AppearancePanel &AppearanceDialog::currentPanel() const
{
    return m_window.appearancePanels().at(m_currentRow);
}

void AppearanceDialog::selectPanel(const QString &panelId)
{
    if (panelId.isEmpty()) {
        return;
    }
    for (int row = 0; row < m_panels->count(); ++row) {
        if (m_panels->item(row)->data(Qt::UserRole).toString() == panelId) {
            m_panels->setCurrentRow(row);
            return;
        }
    }
    showError(tr("Unknown appearance panel: %1").arg(panelId));
}

void AppearanceDialog::rebuildPanelList()
{
    const QSignalBlocker blocker(m_panels);
    m_panels->clear();
    for (const auto &panel : m_window.appearancePanels()) {
        auto *item = new QListWidgetItem(panel.displayName(), m_panels);
        item->setData(Qt::UserRole, panel.id);
    }
    m_panels->setCurrentRow(m_currentRow);
}

QString AppearanceDialog::fontRoleName(const QString &role) const
{
    const QMap<QString, QString> names{
        {QStringLiteral("text"), tr("Text size")},
        {QStringLiteral("callsign"), tr("Callsign size")},
        {QStringLiteral("sentExchange"), tr("Sent exchange size")},
        {QStringLiteral("receivedExchange"), tr("Received exchange size")},
        {QStringLiteral("caption"), tr("Field caption size")},
        {QStringLiteral("header"), tr("Header size")},
        {QStringLiteral("info"), tr("Callsign information size")},
        {QStringLiteral("badge"), tr("Status badge size")},
        {QStringLiteral("axis"), tr("Frequency axis size")},
        {QStringLiteral("worked"), tr("Worked spot size")},
        {QStringLiteral("invalid"), tr("Invalid QSO size")},
        {QStringLiteral("item"), tr("Partial callsign size")},
        {QStringLiteral("exactMatch"), tr("Exact match size")},
        {QStringLiteral("title"), tr("Title size")},
        {QStringLiteral("result"), tr("Final score size")},
        {QStringLiteral("chart"), tr("Chart label size")},
        {QStringLiteral("status"), tr("CW status size")},
        {QStringLiteral("labels"), tr("Label size")}
    };
    Q_ASSERT(names.contains(role));
    return names.value(role);
}

void AppearanceDialog::rebuildControls()
{
    const bool expanded = m_advanced != nullptr && m_advanced->isChecked();
    if (QWidget *old = m_scroll->takeWidget()) {
        for (QObject *child : old->findChildren<QObject *>()) {
            disconnect(child, nullptr, this, nullptr);
        }
        old->hide();
        old->deleteLater();
    }
    auto *form = new QWidget;
    auto *layout = new QVBoxLayout(form);
    auto *basic = new QFormLayout;
    layout->addLayout(basic);
    m_advanced = new QGroupBox(tr("Advanced"), form);
    m_advanced->setObjectName(QStringLiteral("appearanceAdvanced"));
    m_advanced->setCheckable(true);
    auto *advancedContent = new QWidget(m_advanced);
    auto *advanced = new QFormLayout(advancedContent);
    auto *advancedLayout = new QVBoxLayout(m_advanced);
    advancedLayout->addWidget(advancedContent);
    advancedContent->setVisible(expanded);
    m_advanced->setChecked(expanded);
    connect(m_advanced, &QGroupBox::toggled, advancedContent, &QWidget::setVisible);
    layout->addWidget(m_advanced);
    layout->addStretch();
    const auto &panel = currentPanel();
    const auto overrides = m_draft.value(panel.id);
    ResolvedPanelAppearance resolved;
    QString error;
    if (!resolvePanelAppearance(panel, overrides, resolved, error)) {
        showError(error);
        m_scroll->setWidget(form);
        return;
    }
    for (const auto &role : panel.colorRoles()) {
        auto *row = new QWidget(form);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *edit = new QLineEdit(m_invalidColors.value(
            role.id, resolved.colors.value(role.id).name(QColor::HexArgb)), row);
        edit->setObjectName(QStringLiteral("appearanceColor_") + role.id);
        edit->setToolTip(tr("Default: %1").arg(panel.defaultColors.value(role.id).name(QColor::HexArgb)));
        rowLayout->addWidget(edit, 1);
        auto *swatch = new QFrame(row);
        swatch->setObjectName(QStringLiteral("appearanceSwatch_") + role.id);
        swatch->setFixedSize(20, 20);
        rowLayout->addWidget(swatch);
        const auto paintSwatch = [swatch](const QColor &color) {
            paintColorSwatch(swatch, color);
        };
        paintSwatch(resolved.colors.value(role.id));
        auto *choose = new QPushButton(tr("Choose..."), row);
        choose->setObjectName(QStringLiteral("appearanceChooseColor_") + role.id);
        choose->setAutoDefault(false);
        rowLayout->addWidget(choose);
        auto *reset = new QPushButton(tr("Default"), row);
        reset->setAutoDefault(false);
        reset->setObjectName(QStringLiteral("appearanceResetColor_") + role.id);
        reset->setEnabled(overrides.colors.contains(role.id) || m_invalidColors.contains(role.id));
        rowLayout->addWidget(reset);
        connect(edit, &QLineEdit::textChanged, this,
                [this, reset, paintSwatch, id = role.id](const QString &text) {
            const QColor color(text);
            if (!color.isValid()) {
                m_invalidColors.insert(id, text);
                reset->setEnabled(true);
                showError(tr("Invalid color: %1").arg(text));
                updateMessages();
                return;
            }
            m_invalidColors.remove(id);
            m_draft[currentPanelId()].colors.insert(id, color);
            reset->setEnabled(true);
            paintSwatch(color);
            preview();
        });
        connect(choose, &QPushButton::clicked, this, [this, edit, name = role.displayName()] {
            const auto previousDraft = m_draft;
            const auto previousInvalid = m_invalidColors;
            QColorDialog picker(QColor(edit->text()), this);
            picker.setWindowTitle(tr("Choose %1").arg(name));
            picker.setOption(QColorDialog::ShowAlphaChannel);
            connect(&picker, &QColorDialog::currentColorChanged, this, [edit](const QColor &color) {
                edit->setText(color.name(QColor::HexArgb));
            });
            if (picker.exec() != QDialog::Accepted) {
                m_draft = previousDraft;
                m_invalidColors = previousInvalid;
                rebuildControls();
                preview();
            }
        });
        connect(reset, &QPushButton::clicked, this, [this, id = role.id] {
            m_draft[currentPanelId()].colors.remove(id);
            m_invalidColors.remove(id);
            prunePanel();
            rebuildControls();
            preview();
        });
        (role.advanced ? advanced : basic)->addRow(role.displayName(), row);
    }
    for (auto font = resolved.fonts.cbegin(); font != resolved.fonts.cend(); ++font) {
        auto *row = new QWidget(form);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *size = new QSpinBox(row);
        size->setObjectName(QStringLiteral("appearanceFont_") + font.key());
        size->setRange(8, 32);
        size->setSuffix(tr(" pt"));
        size->setValue(qRound(font->pointSizeF()));
        size->setKeyboardTracking(false);
        size->setToolTip(tr("Default: %1").arg(panel.defaultFonts.value(font.key()).pointSizeF()));
        rowLayout->addWidget(size, 1);
        auto *reset = new QPushButton(tr("Default"), row);
        reset->setAutoDefault(false);
        reset->setObjectName(QStringLiteral("appearanceResetFont_") + font.key());
        reset->setEnabled(overrides.fontPointSizes.contains(font.key()));
        rowLayout->addWidget(reset);
        connect(size, &QSpinBox::valueChanged, this, [this, reset, id = font.key()](int value) {
            m_draft[currentPanelId()].fontPointSizes.insert(id, value);
            reset->setEnabled(true);
            preview();
        });
        connect(reset, &QPushButton::clicked, this, [this, id = font.key()] {
            m_draft[currentPanelId()].fontPointSizes.remove(id);
            prunePanel();
            rebuildControls();
            preview();
        });
        const bool primary = font.key() == QLatin1String("text")
            || font.key() == QLatin1String("callsign") || font.key() == QLatin1String("sentExchange")
            || font.key() == QLatin1String("receivedExchange");
        (primary ? basic : advanced)->addRow(fontRoleName(font.key()), row);
    }
    m_scroll->setWidget(form);
    updateMessages();
}

void AppearanceDialog::prunePanel()
{
    const auto overrides = m_draft.value(currentPanelId());
    if (overrides.colors.isEmpty() && overrides.fontPointSizes.isEmpty()) {
        m_draft.remove(currentPanelId());
    }
}

void AppearanceDialog::showError(const QString &error)
{
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
}

void AppearanceDialog::updateMessages()
{
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(m_invalidColors.isEmpty());
    m_buttons->button(QDialogButtonBox::Apply)->setEnabled(m_invalidColors.isEmpty());
    m_warning->setPlainText(m_window.appearanceWarnings().join(QLatin1Char('\n')));
    m_warning->setVisible(!m_warning->toPlainText().isEmpty());
}

void AppearanceDialog::preview()
{
    QString error;
    if (!m_window.applyAppearanceOverrides(m_draft, error)) {
        showError(error);
        return;
    }
    ResolvedPanelAppearance resolved;
    const auto overrides = m_draft.value(currentPanelId());
    if (!resolvePanelAppearance(currentPanel(), overrides, resolved, error)) {
        showError(error);
        return;
    }
    for (auto color = resolved.colors.cbegin(); color != resolved.colors.cend(); ++color) {
        if (!overrides.colors.contains(color.key()) && !m_invalidColors.contains(color.key())) {
            auto *edit = m_scroll->widget()->findChild<QLineEdit *>(
                QStringLiteral("appearanceColor_") + color.key());
            const QSignalBlocker blocker(edit);
            edit->setText(color->name(QColor::HexArgb));
            paintColorSwatch(m_scroll->widget()->findChild<QFrame *>(
                QStringLiteral("appearanceSwatch_") + color.key()), color.value());
        }
    }
    for (auto font = resolved.fonts.cbegin(); font != resolved.fonts.cend(); ++font) {
        if (!overrides.fontPointSizes.contains(font.key())) {
            auto *size = m_scroll->widget()->findChild<QSpinBox *>(
                QStringLiteral("appearanceFont_") + font.key());
            const QSignalBlocker blocker(size);
            size->setValue(qRound(font->pointSizeF()));
        }
    }
    if (m_invalidColors.isEmpty()) {
        showError({});
    } else {
        showError(tr("Invalid color: %1").arg(m_invalidColors.first()));
    }
    updateMessages();
}

bool AppearanceDialog::save()
{
    if (!m_invalidColors.isEmpty()) {
        showError(tr("Correct invalid colors before saving."));
        return false;
    }
    QString error;
    QSettings settings;
    if (!saveAppearanceSettings(settings, m_window.appearancePanels(), m_draft, error)) {
        const QString message = tr("Unable to save appearance: %1").arg(error);
        showError(message);
        qWarning().noquote() << message;
        return false;
    }
    m_committed = m_draft;
    showError({});
    return true;
}

void AppearanceDialog::accept()
{
    if (save()) {
        QDialog::accept();
    }
}

void AppearanceDialog::reject()
{
    QString error;
    if (!m_window.applyAppearanceOverrides(m_committed, error)) {
        showError(tr("Unable to restore appearance: %1").arg(error));
        return;
    }
    QDialog::reject();
}

void AppearanceDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() != QEvent::LanguageChange) {
        return;
    }
    setWindowTitle(tr("Window appearance"));
    // The standard button box handles LanguageChange after its parent.
    QTimer::singleShot(0, this, [this] {
        m_buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
        m_buttons->button(QDialogButtonBox::Apply)->setText(tr("Apply"));
        m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    });
    findChild<QLabel *>(QStringLiteral("appearanceDescription"))->setText(
        tr("Changes preview immediately. Apply saves them; Cancel restores the last saved appearance."));
    findChild<QPushButton *>(QStringLiteral("appearanceResetPanel"))->setText(tr("Defaults for panel"));
    findChild<QPushButton *>(QStringLiteral("appearanceResetAll"))->setText(tr("Defaults for all"));
    rebuildPanelList();
    rebuildControls();
}

} // namespace logger
