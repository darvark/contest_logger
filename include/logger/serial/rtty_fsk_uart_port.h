// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_uart_transmitter.h"

#include <QString>

namespace logger {

struct RttyFskUartPortConfig {
    QString path;
    bool confirmedNoPttWiring = false;
    bool confirmedFiveBitUart = false;
};

// Linux only. Opening/closing can change DTR and RTS. TXD polarity is fixed
// by the UART/interface; neither driver readback nor queue status proves
// physical framing, speed or the end of RF transmission.
RttyFskUartTransmitter::PortFactory makeRttyFskUartPortFactory(RttyFskUartPortConfig config);

} // namespace logger
