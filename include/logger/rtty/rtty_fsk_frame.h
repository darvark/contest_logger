// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_baudot.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace logger {

struct RttyFskConfig {
    double stopBits = 1.5;
    int preambleLetters = 3;
    bool unshiftOnSpace = true;
    RttyBaudotVariant variant = RttyBaudotVariant::Ita2;
};

struct RttyFskSymbol {
    bool mark;
    unsigned halfBits;
};

// code and stopBits must be validated by the caller.
std::array<RttyFskSymbol, 7> rttyFskCodeSymbols(std::uint8_t code, double stopBits);

// A finite, logical FSK message. It does not open a port, key a line or PTT,
// measure timing, apply electrical polarity, or confirm transmission.
class RttyFskFrame final {
public:
    RttyFskFrame(const RttyFskConfig &config, const std::string &text);

    const std::string &acceptedText() const { return m_message.text; }
    // Five-bit data codes; a UART must supply start/stop framing itself.
    const std::vector<std::uint8_t> &serialCodes() const { return m_message.codes; }
    // Start, five LSB-first data symbols and stop, with duration in half-bits.
    const std::vector<RttyFskSymbol> &symbols() const { return m_symbols; }

private:
    RttyBaudotMessage m_message;
    std::vector<RttyFskSymbol> m_symbols;
};

} // namespace logger
