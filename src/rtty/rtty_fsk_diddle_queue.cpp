// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_fsk_diddle_queue.h"

#include "core/baudot.h"

#include <stdexcept>

namespace logger {

RttyFskDiddleQueue::RttyFskDiddleQueue(const RttyFskConfig &config) : m_config(config)
{
    // Validate all frame and alphabet settings before the output is opened.
    RttyFskFrame(config, "E");
}

std::string RttyFskDiddleQueue::append(const std::string &text)
{
    if (m_finishing) throw std::logic_error("RTTY FSK diddle stream is finishing");
    const auto message = encodeRttyBaudot(text, m_config.variant, m_config.unshiftOnSpace,
                                          m_hasText ? 0 : m_config.preambleLetters);
    if (message.codes.size() > maxPendingCodes - m_codes.size())
        throw std::length_error("RTTY FSK diddle queue is full");
    auto codes = m_codes;
    codes.insert(codes.end(), message.codes.begin(), message.codes.end());
    m_codes.swap(codes);
    m_hasText = true;
    return message.text;
}

void RttyFskDiddleQueue::requestFinish()
{
    m_finishing = true;
}

std::optional<std::uint8_t> RttyFskDiddleQueue::next()
{
    if (!m_codes.empty()) {
        const auto code = m_codes.front();
        m_codes.pop_front();
        return code;
    }
    if (m_finishing) return std::nullopt;
    return gtty::baudot::LTRS;
}

} // namespace logger
