// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

#include <memory>
#include <optional>
#include <cstdint>

namespace logger {

enum class SerialPortUse { Existing, Fsk };

// Coordinates participating users in this process only. It does not open a
// port, validate a serial driver, or prove that another process or physical
// device is not using it. FSK requires identifiable Linux device nodes.
class SerialPortReservation final {
public:
    static std::unique_ptr<SerialPortReservation> acquire(const QString &path,
                                                          SerialPortUse use,
                                                          QString *error);
    bool matchesDevicePath(const QString &path, QString *error) const;
    // The caller must retain this reservation and the open handle. This
    // detects some device/path changes, not all unplug/replug or alias races.
    bool matchesOpenDevice(const QString &path, std::intptr_t handle, QString *error) const;
    ~SerialPortReservation();
    SerialPortReservation(const SerialPortReservation &) = delete;
    SerialPortReservation &operator=(const SerialPortReservation &) = delete;

private:
    SerialPortReservation(SerialPortUse use, std::optional<quint64> identity);

    SerialPortUse m_use;
    std::optional<quint64> m_identity;
    bool m_active = false;
};

} // namespace logger
