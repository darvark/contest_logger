// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_line_transmitter.h"

#include <cstdint>
#include <memory>
#include <string>

namespace logger {

enum class RttyFskSerialPin { Dtr, Rts };

// An already-open port whose owner has reserved it exclusively for FSK.
class RttyFskSerialControl {
public:
    virtual ~RttyFskSerialControl() = default;
    virtual bool setAsserted(bool asserted, std::string &error) = 0;
};

class RttyFskSerialLine final : public RttyFskLine {
public:
    RttyFskSerialLine(std::unique_ptr<RttyFskSerialControl> port, bool markAsserted);
    bool setMark(bool mark, std::string &error) override;

private:
    std::unique_ptr<RttyFskSerialControl> m_port;
    bool m_markAsserted;
};

// Borrows a POSIX fd or Windows HANDLE; it never opens or closes it. The caller
// must keep the handle alive, prevent all concurrent access and verify that
// neither modem line is connected to PTT. Validation does not key either line.
// Driver success is not confirmation of the physical electrical state.
std::unique_ptr<RttyFskSerialControl> makeRttyFskNativeSerialControl(
    std::intptr_t nativeHandle, RttyFskSerialPin pin, std::string &error);

} // namespace logger
