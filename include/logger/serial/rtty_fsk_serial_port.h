// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_serial_line.h"

#include <QString>

#include <memory>

namespace logger {

struct RttyFskSerialPortConfig {
    QString path;
    RttyFskSerialPin pin = RttyFskSerialPin::Dtr;
    bool markAsserted = false;
    bool confirmedNoPttWiring = false;
};

// Opening and closing a serial port can change both modem lines. The caller
// must physically verify that neither controls PTT, and arbitrate against
// other processes and hardware. This function can block in the driver.
// The returned line owns the handle and reservation until destruction.
std::unique_ptr<RttyFskLine> openRttyFskSerialPort(const RttyFskSerialPortConfig &config,
                                                   QString &error);

// The captured configuration is opened by the FSK worker, not by the caller.
RttyFskLineTransmitter::LineFactory makeRttyFskSerialLineFactory(RttyFskSerialPortConfig config);

} // namespace logger
