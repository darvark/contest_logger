// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/ui/otrsp_config_dialog.h"

#include "logger/radio/band_plan.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace logger {

OtrspConfigDialog::OtrspConfigDialog(const OtrspConfig &config, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("OTRSP SO2R controller"));
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    auto *connectionTab = new QWidget(tabs);
    auto *connectionLayout = new QVBoxLayout(connectionTab);

    m_enabled = new QCheckBox(tr("Enable OTRSP control"), connectionTab);
    m_enabled->setObjectName(QStringLiteral("otrspEnabled"));
    m_enabled->setChecked(config.enabled);
    connectionLayout->addWidget(m_enabled);

    auto *transportForm = new QFormLayout;
    m_transport = new QComboBox(connectionTab);
    m_transport->setObjectName(QStringLiteral("otrspTransport"));
    m_transport->addItem(tr("Serial (9600, 8N1)"),
                         static_cast<int>(OtrspTransport::Serial));
    m_transport->addItem(tr("TCP"),
                         static_cast<int>(OtrspTransport::Tcp));
    m_transport->setCurrentIndex(
        m_transport->findData(static_cast<int>(config.transport)));
    transportForm->addRow(tr("Transport:"), m_transport);
    connectionLayout->addLayout(transportForm);

    m_serialGroup = new QGroupBox(tr("Serial connection"), connectionTab);
    m_serialGroup->setObjectName(QStringLiteral("otrspSerialGroup"));
    auto *serialForm = new QFormLayout(m_serialGroup);
    m_serialPort = new QLineEdit(config.serialPort, m_serialGroup);
    m_serialPort->setObjectName(QStringLiteral("otrspSerialPort"));
    m_serialPort->setPlaceholderText(tr("/dev/ttyUSB0 or COM3"));
    serialForm->addRow(tr("Serial port:"), m_serialPort);
    connectionLayout->addWidget(m_serialGroup);

    m_tcpGroup = new QGroupBox(tr("TCP connection"), connectionTab);
    m_tcpGroup->setObjectName(QStringLiteral("otrspTcpGroup"));
    auto *tcpForm = new QFormLayout(m_tcpGroup);
    m_host = new QLineEdit(config.host, m_tcpGroup);
    m_host->setObjectName(QStringLiteral("otrspHost"));
    tcpForm->addRow(tr("Host:"), m_host);
    m_port = new QSpinBox(m_tcpGroup);
    m_port->setObjectName(QStringLiteral("otrspPort"));
    m_port->setRange(1, 65535);
    m_port->setValue(config.port);
    tcpForm->addRow(tr("TCP port:"), m_port);
    connectionLayout->addWidget(m_tcpGroup);

    m_timeout = new QSpinBox(connectionTab);
    m_timeout->setObjectName(QStringLiteral("otrspTimeout"));
    m_timeout->setRange(100, 30000);
    m_timeout->setSingleStep(100);
    m_timeout->setSuffix(tr(" ms"));
    m_timeout->setValue(config.timeoutMs);
    auto *timeoutForm = new QFormLayout;
    timeoutForm->addRow(tr("Response timeout:"), m_timeout);
    connectionLayout->addLayout(timeoutForm);

    m_autoConnect = new QCheckBox(tr("Connect automatically at startup"),
                                  connectionTab);
    m_autoConnect->setObjectName(QStringLiteral("otrspAutoConnect"));
    m_autoConnect->setChecked(config.autoConnect);
    connectionLayout->addWidget(m_autoConnect);
    connectionLayout->addStretch();
    tabs->addTab(connectionTab, tr("Connection"));

    auto *operationTab = new QWidget(tabs);
    auto *operationLayout = new QVBoxLayout(operationTab);
    auto *operationForm = new QFormLayout;
    m_receiveMode = new QComboBox(operationTab);
    m_receiveMode->setObjectName(QStringLiteral("otrspReceiveMode"));
    m_receiveMode->addItem(tr("Follow transmit radio"),
                            static_cast<int>(OtrspReceiveMode::FollowTransmit));
    m_receiveMode->addItem(tr("Radio A only"),
                            static_cast<int>(OtrspReceiveMode::RadioA));
    m_receiveMode->addItem(tr("Radio B only"),
                            static_cast<int>(OtrspReceiveMode::RadioB));
    m_receiveMode->addItem(tr("Stereo (A left, B right)"),
                            static_cast<int>(OtrspReceiveMode::Stereo));
    m_receiveMode->addItem(tr("Reverse stereo (A right, B left)"),
                            static_cast<int>(OtrspReceiveMode::ReverseStereo));
    m_receiveMode->setCurrentIndex(
        m_receiveMode->findData(static_cast<int>(config.receiveMode)));
    operationForm->addRow(tr("Receive selection:"), m_receiveMode);

    m_verifyTransmitFocus =
        new QCheckBox(tr("Verify transmit radio before CW transmission"),
                      operationTab);
    m_verifyTransmitFocus->setObjectName(QStringLiteral("otrspVerifyTransmitFocus"));
    m_verifyTransmitFocus->setChecked(config.verifyTransmitFocus);
    operationForm->addRow(QString(), m_verifyTransmitFocus);
    operationLayout->addLayout(operationForm);

    auto *radioAGroup = new QGroupBox(tr("Radio A auxiliary output"), operationTab);
    radioAGroup->setObjectName(QStringLiteral("otrspAuxiliaryRadioA"));
    auto *radioAForm = new QFormLayout(radioAGroup);
    m_auxiliaryPortA = new QSpinBox(radioAGroup);
    m_auxiliaryPortA->setObjectName(QStringLiteral("otrspAuxiliaryPortA"));
    m_auxiliaryPortA->setRange(1, 9);
    m_auxiliaryPortA->setValue(config.auxiliaryPortA);
    radioAForm->addRow(tr("OTRSP AUX port:"), m_auxiliaryPortA);
    m_auxiliaryMapA = new QLineEdit(radioAGroup);
    m_auxiliaryMapA->setObjectName(QStringLiteral("otrspAuxiliaryMapA"));
    m_auxiliaryMapA->setPlaceholderText(tr("20m=1, 40m=2"));
    radioAForm->addRow(tr("Band to value:"), m_auxiliaryMapA);
    operationLayout->addWidget(radioAGroup);

    auto *radioBGroup = new QGroupBox(tr("Radio B auxiliary output"), operationTab);
    radioBGroup->setObjectName(QStringLiteral("otrspAuxiliaryRadioB"));
    auto *radioBForm = new QFormLayout(radioBGroup);
    m_auxiliaryPortB = new QSpinBox(radioBGroup);
    m_auxiliaryPortB->setObjectName(QStringLiteral("otrspAuxiliaryPortB"));
    m_auxiliaryPortB->setRange(1, 9);
    m_auxiliaryPortB->setValue(config.auxiliaryPortB);
    radioBForm->addRow(tr("OTRSP AUX port:"), m_auxiliaryPortB);
    m_auxiliaryMapB = new QLineEdit(radioBGroup);
    m_auxiliaryMapB->setObjectName(QStringLiteral("otrspAuxiliaryMapB"));
    m_auxiliaryMapB->setPlaceholderText(tr("20m=1, 40m=2"));
    radioBForm->addRow(tr("Band to value:"), m_auxiliaryMapB);
    operationLayout->addWidget(radioBGroup);
    operationLayout->addStretch();
    tabs->addTab(operationTab, tr("Operation"));

    layout->addWidget(tabs);
    connect(m_transport, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this] { updateTransportFields(); });
    updateTransportFields();

    m_result = new QLabel(
        tr("Test sends the OTRSP ping and checks for a response."),
        this);
    m_result->setObjectName(QStringLiteral("otrspTestResult"));
    m_result->setWordWrap(true);
    layout->addWidget(m_result);

    auto *buttons = new QDialogButtonBox(this);
    auto *testButton = buttons->addButton(tr("Test"), QDialogButtonBox::ActionRole);
    testButton->setObjectName(QStringLiteral("otrspTestButton"));
    auto *connectButton = buttons->addButton(tr("Save && connect"),
                                             QDialogButtonBox::AcceptRole);
    connectButton->setObjectName(QStringLiteral("otrspConnectButton"));
    auto *disconnectButton = buttons->addButton(tr("Disconnect"),
                                                QDialogButtonBox::DestructiveRole);
    disconnectButton->setObjectName(QStringLiteral("otrspDisconnectButton"));
    auto *saveButton = buttons->addButton(tr("Save only"), QDialogButtonBox::ApplyRole);
    saveButton->setObjectName(QStringLiteral("otrspSaveButton"));
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(testButton, &QPushButton::clicked,
            this, &OtrspConfigDialog::runTest);
    connect(connectButton, &QPushButton::clicked, this, [this] {
        m_enabled->setChecked(true);
        acceptAction(Action::Connect);
    });
    connect(disconnectButton, &QPushButton::clicked, this, [this] {
        acceptAction(Action::Disconnect);
    });
    connect(saveButton, &QPushButton::clicked, this, [this] {
        acceptAction(Action::Save);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

bool OtrspConfigDialog::config(OtrspConfig *result, QString *error) const
{
    if (result == nullptr) {
        if (error != nullptr) {
            *error = tr("An OTRSP configuration result is required.");
        }
        return false;
    }
    OtrspConfig value;
    value.enabled = m_enabled->isChecked();
    value.transport = static_cast<OtrspTransport>(m_transport->currentData().toInt());
    value.serialPort = m_serialPort->text().trimmed();
    value.host = m_host->text().trimmed();
    value.port = m_port->value();
    value.timeoutMs = m_timeout->value();
    value.verifyTransmitFocus = m_verifyTransmitFocus->isChecked();
    value.autoConnect = m_autoConnect->isChecked();
    value.receiveMode =
        static_cast<OtrspReceiveMode>(m_receiveMode->currentData().toInt());
    value.auxiliaryPortA = m_auxiliaryPortA->value();
    value.auxiliaryPortB = m_auxiliaryPortB->value();
    if (!parseAuxiliaryMap(m_auxiliaryMapA->text(),
                           &value.auxiliaryBandValuesA, error)
        || !parseAuxiliaryMap(m_auxiliaryMapB->text(),
                              &value.auxiliaryBandValuesB, error)
        || !validateOtrspConfig(value, error)) {
        return false;
    }
    *result = value;
    return true;
}

OtrspConfigDialog::Action OtrspConfigDialog::action() const
{
    return m_action;
}

void OtrspConfigDialog::updateTransportFields()
{
    const bool serial = m_transport->currentData().toInt()
        == static_cast<int>(OtrspTransport::Serial);
    m_serialGroup->setVisible(serial);
    m_tcpGroup->setVisible(!serial);
}

void OtrspConfigDialog::runTest()
{
    OtrspConfig value;
    QString error;
    if (!config(&value, &error)) {
        showResult(error, false);
        return;
    }
    m_result->setText(tr("Testing OTRSP connection..."));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QApplication::processEvents();
    const OtrspProbeResult result = probeOtrsp(value, value.timeoutMs);
    QApplication::restoreOverrideCursor();
    showResult(result.message, result.ok);
}

void OtrspConfigDialog::acceptAction(Action action)
{
    OtrspConfig value;
    QString error;
    if (!config(&value, &error)) {
        showResult(error, false);
        return;
    }
    m_action = action;
    accept();
}

bool OtrspConfigDialog::parseAuxiliaryMap(const QString &text,
                                         QMap<QString, int> *values,
                                         QString *error) const
{
    if (values == nullptr) {
        if (error != nullptr) {
            *error = tr("An OTRSP auxiliary mapping result is required.");
        }
        return false;
    }
    values->clear();
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return true;
    }
    const QStringList entries = trimmed.split(
        QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const qsizetype separator = entry.indexOf(QLatin1Char('='));
        if (separator <= 0 || separator == entry.size() - 1
            || entry.indexOf(QLatin1Char('='), separator + 1) >= 0) {
            if (error != nullptr) {
                *error = tr("Use band=value entries, for example 20m=1, 40m=2.");
            }
            return false;
        }
        const QString band = entry.left(separator).trimmed().toLower();
        bool valueOk = false;
        const int value = entry.mid(separator + 1).toInt(&valueOk);
        if (!frequencyRangeForBand(band).has_value() || !valueOk
            || value < 0 || value > 255 || values->contains(band)) {
            if (error != nullptr) {
                *error = tr("Invalid or repeated OTRSP band mapping: %1.")
                             .arg(entry);
            }
            return false;
        }
        values->insert(band, value);
    }
    return true;
}

void OtrspConfigDialog::showResult(const QString &text, bool success)
{
    m_result->setStyleSheet(success
        ? QStringLiteral("color: #1b5e20; font-weight: bold;")
        : QStringLiteral("color: #c62828; font-weight: bold;"));
    m_result->setText(text);
}

} // namespace logger
