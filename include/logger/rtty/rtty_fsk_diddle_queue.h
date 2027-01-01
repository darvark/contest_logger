// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_frame.h"

#include <deque>
#include <optional>

namespace logger {

// Callers serialize access. Codes are queued, not confirmed as transmitted.
class RttyFskDiddleQueue final {
public:
    explicit RttyFskDiddleQueue(const RttyFskConfig &config);
    std::string append(const std::string &text);
    void requestFinish();
    // Produces idle LTRS while open; after finishing, nullopt means drained.
    std::optional<std::uint8_t> next();

private:
    static constexpr std::size_t maxPendingCodes = 4096;
    RttyFskConfig m_config;
    std::deque<std::uint8_t> m_codes;
    bool m_hasText = false;
    bool m_finishing = false;
};

} // namespace logger
