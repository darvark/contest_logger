// SPDX-License-Identifier: GPL-3.0-only
#include "logger/serial/rtty_fsk_uart_port.h"
#include "logger/serial/serial_port_reservation.h"

#include <QFile>
#include <QFileInfo>
#include <QDebug>

#include <cmath>
#include <utility>

#ifdef Q_OS_LINUX
#include <asm/termbits.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <system_error>
#include <unistd.h>
#endif

namespace logger {
namespace {
#ifdef Q_OS_LINUX
std::string ioError(const char *action)
{
    return std::string(action) + ": " + std::error_code(errno, std::generic_category()).message();
}

class UartPort final : public RttyFskUartPort {
public:
    UartPort(QString path, std::unique_ptr<SerialPortReservation> reservation, int fd)
        : m_path(std::move(path)), m_reservation(std::move(reservation)), m_fd(fd) {}
    ~UartPort() override {
        const auto error = close();
        if (!error.empty()) qWarning() << QString::fromStdString(error);
    }

    bool writeCode(std::uint8_t code, std::string &error) override
    {
        if (!verify(error)) return false;
        const auto written = ::write(m_fd, &code, 1);
        if (written != 1) {
            error = written < 0 ? ioError("RTTY FSK UART write failed")
                                : "RTTY FSK UART write accepted no data";
            return false;
        }
        return true;
    }
    bool queued(std::size_t &bytes, std::string &error) override
    {
        if (!verify(error)) return false;
        int pending = 0;
        if (::ioctl(m_fd, TIOCOUTQ, &pending) < 0 || pending < 0) {
            error = ioError("RTTY FSK UART queue query failed");
            return false;
        }
        bytes = static_cast<std::size_t>(pending);
        return true;
    }
    std::string close() override
    {
        if (m_fd < 0) return {};
        const int fd = std::exchange(m_fd, -1);
        const bool ok = ::close(fd) == 0;
        const std::string error = ok ? std::string{} : ioError("RTTY FSK UART close failed");
        m_reservation.reset();
        return error;
    }
private:
    bool verify(std::string &error)
    {
        QString message;
        if (m_reservation && m_reservation->matchesOpenDevice(m_path, m_fd, &message)) return true;
        error = message.toStdString();
        return false;
    }
    QString m_path;
    std::unique_ptr<SerialPortReservation> m_reservation;
    int m_fd;
};
#endif
} // namespace

RttyFskUartTransmitter::PortFactory makeRttyFskUartPortFactory(RttyFskUartPortConfig config)
{
    return [config = std::move(config)](double baud, double stopBits, std::string &error)
        -> std::unique_ptr<RttyFskUartPort> {
        error.clear();
        if (!config.confirmedNoPttWiring || !config.confirmedFiveBitUart) {
            error = "Confirm modem lines are isolated from PTT and UART 5-bit framing is physically verified";
            return {};
        }
#ifdef Q_OS_LINUX
        if (!std::isfinite(baud) || baud < 30 || baud > 100
            || (stopBits != 1.0 && stopBits != 1.5 && stopBits != 2.0)) {
            error = "Invalid RTTY FSK UART timing";
            return {};
        }
        QString message;
        auto reservation = SerialPortReservation::acquire(config.path, SerialPortUse::Fsk, &message);
        if (!reservation) { error = message.toStdString(); return {}; }
        const QString path = QFileInfo(config.path).canonicalFilePath();
        if (!reservation->matchesDevicePath(config.path, &message)
            || !reservation->matchesDevicePath(path, &message)) {
            error = message.toStdString();
            return {};
        }
        const QString deviceName = QFileInfo(path).fileName();
        const QString driver = QFileInfo(QStringLiteral("/sys/class/tty/%1/device/driver").arg(deviceName))
                                   .symLinkTarget();
        if (driver.isEmpty()) {
            error = "Cannot identify the UART driver";
            return {};
        }
        if (QFileInfo(driver).fileName() == QStringLiteral("ftdi_sio")) {
            error = "FTDI UART cannot reliably transmit five data bits";
            return {};
        }
        const QByteArray encoded = QFile::encodeName(path);
        const int fd = ::open(encoded.constData(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) { error = ioError("RTTY FSK UART open failed"); return {}; }
        auto port = std::make_unique<UartPort>(config.path, std::move(reservation), fd);
        std::size_t queued = 0;
        if (!port->queued(queued, error)) return {};
        if (queued) {
            error = "RTTY FSK UART output queue is not empty";
            return {};
        }
        struct termios2 settings {};
        if (::ioctl(fd, TCGETS2, &settings) < 0) {
            error = ioError("RTTY FSK UART settings query failed");
            return {};
        }
        settings.c_iflag = 0;
        settings.c_oflag = 0;
        settings.c_lflag = 0;
        settings.c_cflag &= ~(CBAUD | CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS | HUPCL);
        settings.c_cflag |= BOTHER | CS5 | CLOCAL | CREAD;
        if (stopBits != 1.0) settings.c_cflag |= CSTOPB;
        settings.c_ispeed = settings.c_ospeed = static_cast<unsigned>(std::lround(baud));
        if (::ioctl(fd, TCSETS2, &settings) < 0 || ::ioctl(fd, TCGETS2, &settings) < 0) {
            error = ioError("RTTY FSK UART settings failed");
            return {};
        }
        if ((settings.c_cflag & (CBAUD | CSIZE | PARENB | CSTOPB | CRTSCTS))
                != (BOTHER | CS5 | (stopBits != 1.0 ? CSTOPB : 0))
            || settings.c_ospeed != static_cast<unsigned>(std::lround(baud))) {
            error = "RTTY FSK UART did not retain the requested framing";
            return {};
        }
        return port;
#else
        Q_UNUSED(baud);
        Q_UNUSED(stopBits);
        error = "RTTY FSK UART is unavailable on this platform";
        return {};
#endif
    };
}

} // namespace logger
