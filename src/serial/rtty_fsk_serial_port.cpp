// SPDX-License-Identifier: GPL-3.0-only
#include "rtty_fsk_serial_port_p.h"

#include "logger/serial/serial_port_reservation.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>

#include <utility>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <fcntl.h>
#include <system_error>
#include <unistd.h>
#endif

namespace logger {
namespace {

#ifdef Q_OS_LINUX
class OwnedDescriptor final {
public:
    explicit OwnedDescriptor(int fd) : m_fd(fd) {}
    OwnedDescriptor(OwnedDescriptor &&other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}
    OwnedDescriptor(const OwnedDescriptor &) = delete;
    OwnedDescriptor &operator=(const OwnedDescriptor &) = delete;
    ~OwnedDescriptor()
    {
        if (m_fd >= 0 && ::close(m_fd) != 0)
            qWarning() << "Unable to close RTTY FSK serial port:"
                       << QString::fromStdString(std::error_code(errno, std::generic_category()).message());
    }
    int get() const { return m_fd; }
private:
    int m_fd;
};

class OwnedSerialControl final : public RttyFskSerialControl {
public:
    OwnedSerialControl(QString path, std::unique_ptr<SerialPortReservation> reservation,
                       OwnedDescriptor descriptor, std::unique_ptr<RttyFskSerialControl> control)
        : m_path(std::move(path)), m_reservation(std::move(reservation)),
          m_descriptor(std::move(descriptor)), m_control(std::move(control)) {}

    bool setAsserted(bool asserted, std::string &error) override
    {
        QString verificationError;
        if (!m_reservation->matchesOpenDevice(m_path, m_descriptor.get(), &verificationError)) {
            error = verificationError.toStdString();
            return false;
        }
        return m_control->setAsserted(asserted, error);
    }

private:
    QString m_path;
    std::unique_ptr<SerialPortReservation> m_reservation;
    OwnedDescriptor m_descriptor;
    std::unique_ptr<RttyFskSerialControl> m_control;
};
#endif

} // namespace

std::unique_ptr<RttyFskLine> openRttyFskSerialPort(const RttyFskSerialPortConfig &config,
                                                   QString &error)
{
    return detail::openRttyFskSerialPort(config, error, makeRttyFskNativeSerialControl);
}

RttyFskLineTransmitter::LineFactory makeRttyFskSerialLineFactory(RttyFskSerialPortConfig config)
{
    return [config = std::move(config)](std::string &error) {
        QString openError;
        auto line = openRttyFskSerialPort(config, openError);
        error = openError.toStdString();
        return line;
    };
}

std::unique_ptr<RttyFskLine> detail::openRttyFskSerialPort(
    const RttyFskSerialPortConfig &config, QString &error, FskSerialControlFactory factory)
{
    error.clear();
    if (!config.confirmedNoPttWiring) {
        error = QCoreApplication::translate(
            "logger::RttyFskSerialPort",
            "Confirm that neither serial modem line is connected to PTT before opening the port.");
        return {};
    }
    if (config.pin != RttyFskSerialPin::Dtr && config.pin != RttyFskSerialPin::Rts) {
        error = QCoreApplication::translate("logger::RttyFskSerialPort", "Invalid RTTY FSK serial pin.");
        return {};
    }
    if (!factory) {
        error = QCoreApplication::translate("logger::RttyFskSerialPort", "RTTY FSK serial control is unavailable.");
        return {};
    }
#ifdef Q_OS_LINUX
    auto reservation = SerialPortReservation::acquire(config.path, SerialPortUse::Fsk, &error);
    if (!reservation) return {};
    const QString canonicalPath = QFileInfo(config.path).canonicalFilePath();
    if (!reservation->matchesDevicePath(config.path, &error)
        || !reservation->matchesDevicePath(canonicalPath, &error))
        return {};
    const QByteArray path = QFile::encodeName(canonicalPath);
    const int fd = ::open(path.constData(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        error = QCoreApplication::translate("logger::RttyFskSerialPort",
                                           "Unable to open RTTY FSK serial port: %1")
                    .arg(QString::fromStdString(std::error_code(errno, std::generic_category()).message()));
        return {};
    }
    OwnedDescriptor descriptor(fd);
    if (!reservation->matchesOpenDevice(config.path, fd, &error)) return {};
    std::string controlError;
    auto control = factory(fd, config.pin, controlError);
    if (!control) {
        error = controlError.empty()
            ? QCoreApplication::translate("logger::RttyFskSerialPort", "RTTY FSK serial control is unavailable.")
            : QString::fromStdString(controlError);
        return {};
    }
    auto owned = std::make_unique<OwnedSerialControl>(config.path, std::move(reservation),
                                                       std::move(descriptor), std::move(control));
    return std::make_unique<RttyFskSerialLine>(std::move(owned), config.markAsserted);
#else
    Q_UNUSED(factory);
    error = QCoreApplication::translate(
        "logger::RttyFskSerialPort", "RTTY FSK serial ports are unavailable on this platform.");
    return {};
#endif
}

} // namespace logger
