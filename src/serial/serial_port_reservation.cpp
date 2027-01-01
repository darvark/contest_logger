// SPDX-License-Identifier: GPL-3.0-only
#include "logger/serial/serial_port_reservation.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QSet>

#include <mutex>
#include <climits>

#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <sys/sysmacros.h>
#endif

namespace logger {
namespace {

struct Reservations {
    std::mutex mutex;
    QHash<quint64, int> existing;
    QSet<quint64> fsk;
    int unresolved = 0;
};

Reservations &reservations()
{
    static Reservations state;
    return state;
}

std::optional<quint64> deviceIdentity(const QString &path)
{
#ifdef Q_OS_LINUX
    // Relative names and multiplexing devices cannot reliably identify a port.
    if (!path.startsWith(QLatin1Char('/')) || path.contains(QChar::Null))
        return std::nullopt;
    struct stat status {};
    const QByteArray encoded = QFile::encodeName(path);
    if (::stat(encoded.constData(), &status) != 0 || !S_ISCHR(status.st_mode))
        return std::nullopt;
    const auto majorNumber = major(status.st_rdev);
    const auto minorNumber = minor(status.st_rdev);
    if ((majorNumber == 5 && minorNumber <= 2)
        || (majorNumber == 4 && minorNumber == 0))
        return std::nullopt;
    return static_cast<quint64>(status.st_rdev);
#else
    Q_UNUSED(path);
    return std::nullopt;
#endif
}

} // namespace

SerialPortReservation::SerialPortReservation(SerialPortUse use,
                                             std::optional<quint64> identity)
    : m_use(use), m_identity(identity)
{
}

std::unique_ptr<SerialPortReservation> SerialPortReservation::acquire(
    const QString &path, SerialPortUse use, QString *error)
{
    if (error) error->clear();
    const auto identity = deviceIdentity(path);
    auto &state = reservations();
    std::lock_guard lock(state.mutex);
    if (use == SerialPortUse::Fsk && !identity) {
        if (error) *error = QCoreApplication::translate(
            "logger::SerialPortReservation", "Cannot reliably identify the serial port for RTTY FSK.");
        return {};
    }
    if (use == SerialPortUse::Fsk
        && (state.unresolved != 0 || state.existing.contains(*identity)
            || state.fsk.contains(*identity))) {
        if (error) *error = QCoreApplication::translate(
            "logger::SerialPortReservation", "The serial port conflicts with an active or unidentified port.");
        return {};
    }
    if (use == SerialPortUse::Existing
        && ((!identity && !state.fsk.isEmpty())
            || (identity && state.fsk.contains(*identity)))) {
        if (error) *error = QCoreApplication::translate(
            "logger::SerialPortReservation", "The serial port conflicts with an active RTTY FSK reservation.");
        return {};
    }
    auto result = std::unique_ptr<SerialPortReservation>(
        new SerialPortReservation(use, identity));
    if (use == SerialPortUse::Fsk) state.fsk.insert(*identity);
    else if (identity) ++state.existing[*identity];
    else ++state.unresolved;
    result->m_active = true;
    return result;
}

SerialPortReservation::~SerialPortReservation()
{
    if (!m_active) return;
    auto &state = reservations();
    std::lock_guard lock(state.mutex);
    if (m_use == SerialPortUse::Fsk) {
        state.fsk.remove(*m_identity);
    } else if (m_identity) {
        auto it = state.existing.find(*m_identity);
        if (--it.value() == 0) state.existing.erase(it);
    } else {
        --state.unresolved;
    }
}

bool SerialPortReservation::matchesDevicePath(const QString &path, QString *error) const
{
    if (error) error->clear();
    if (m_active && m_use == SerialPortUse::Fsk && m_identity
        && deviceIdentity(path) == m_identity)
        return true;
    if (error) *error = QCoreApplication::translate(
        "logger::SerialPortReservation", "RTTY FSK serial device changed or cannot be verified.");
    return false;
}

bool SerialPortReservation::matchesOpenDevice(const QString &path, std::intptr_t handle,
                                              QString *error) const
{
    if (error) error->clear();
#ifdef Q_OS_LINUX
    if (matchesDevicePath(path, error) && handle >= 0 && handle <= INT_MAX) {
        struct stat status {};
        if (::fstat(static_cast<int>(handle), &status) == 0 && S_ISCHR(status.st_mode)
            && static_cast<quint64>(status.st_rdev) == *m_identity)
            return true;
    }
#else
    Q_UNUSED(path);
    Q_UNUSED(handle);
#endif
    if (error) *error = QCoreApplication::translate(
        "logger::SerialPortReservation", "RTTY FSK serial device changed or cannot be verified.");
    return false;
}

} // namespace logger
