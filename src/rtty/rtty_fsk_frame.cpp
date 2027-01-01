// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_fsk_frame.h"

#include <stdexcept>

namespace logger {

std::array<RttyFskSymbol, 7> rttyFskCodeSymbols(std::uint8_t code, double stopBits)
{
    std::array<RttyFskSymbol, 7> symbols{};
    symbols[0] = {false, 2};
    for (unsigned bit = 0; bit < 5; ++bit)
        symbols[bit + 1] = {(code & (1u << bit)) != 0, 2};
    symbols[6] = {true, static_cast<unsigned>(stopBits * 2)};
    return symbols;
}

RttyFskFrame::RttyFskFrame(const RttyFskConfig &config, const std::string &text)
{
    if (config.stopBits != 1.0 && config.stopBits != 1.5 && config.stopBits != 2.0)
        throw std::invalid_argument("Invalid RTTY FSK stop bits");

    m_message = encodeRttyBaudot(text, config.variant, config.unshiftOnSpace,
                                 config.preambleLetters);
    m_symbols.reserve(m_message.codes.size() * 7);
    for (const auto code : m_message.codes) {
        const auto symbols = rttyFskCodeSymbols(code, config.stopBits);
        m_symbols.insert(m_symbols.end(), symbols.begin(), symbols.end());
    }
}

} // namespace logger
