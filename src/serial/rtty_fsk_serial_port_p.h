// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/serial/rtty_fsk_serial_port.h"

#include <functional>

namespace logger::detail {

using FskSerialControlFactory = std::function<std::unique_ptr<RttyFskSerialControl>(
    std::intptr_t, RttyFskSerialPin, std::string &)>;

std::unique_ptr<RttyFskLine> openRttyFskSerialPort(
    const RttyFskSerialPortConfig &config, QString &error, FskSerialControlFactory factory);

} // namespace logger::detail
