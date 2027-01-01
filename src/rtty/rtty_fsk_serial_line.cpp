// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_fsk_serial_line.h"

#include <stdexcept>
#include <system_error>
#include <utility>

#if defined(__linux__)
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace logger {
namespace {

bool validPin(RttyFskSerialPin pin)
{
    return pin == RttyFskSerialPin::Dtr || pin == RttyFskSerialPin::Rts;
}

#if defined(__linux__)
class NativeSerialControl final : public RttyFskSerialControl {
public:
    NativeSerialControl(int fd, RttyFskSerialPin pin) : m_fd(fd), m_pin(pin) {}

    bool setAsserted(bool asserted, std::string &error) override
    {
        error.clear();
        int flag = m_pin == RttyFskSerialPin::Dtr ? TIOCM_DTR : TIOCM_RTS;
        if (::ioctl(m_fd, asserted ? TIOCMBIS : TIOCMBIC, &flag) < 0) {
            error = "RTTY FSK serial line: " + std::error_code(errno, std::generic_category()).message();
            return false;
        }
        return true;
    }

private:
    int m_fd;
    RttyFskSerialPin m_pin;
};
#elif defined(_WIN32)
class NativeSerialControl final : public RttyFskSerialControl {
public:
    NativeSerialControl(HANDLE handle, RttyFskSerialPin pin) : m_handle(handle), m_pin(pin) {}

    bool setAsserted(bool asserted, std::string &error) override
    {
        error.clear();
        const DWORD command = m_pin == RttyFskSerialPin::Dtr
            ? (asserted ? SETDTR : CLRDTR) : (asserted ? SETRTS : CLRRTS);
        if (!EscapeCommFunction(m_handle, command)) {
            error = "RTTY FSK serial line: "
                + std::error_code(static_cast<int>(GetLastError()), std::system_category()).message();
            return false;
        }
        return true;
    }

private:
    HANDLE m_handle;
    RttyFskSerialPin m_pin;
};
#endif

} // namespace

RttyFskSerialLine::RttyFskSerialLine(std::unique_ptr<RttyFskSerialControl> port,
                                     bool markAsserted)
    : m_port(std::move(port)), m_markAsserted(markAsserted)
{
    if (!m_port)
        throw std::invalid_argument("Invalid RTTY FSK serial line");
}

bool RttyFskSerialLine::setMark(bool mark, std::string &error)
{
    error.clear();
    if (m_port->setAsserted(mark == m_markAsserted, error)) return true;
    if (error.empty()) error = "RTTY FSK serial line write failed";
    return false;
}

std::unique_ptr<RttyFskSerialControl> makeRttyFskNativeSerialControl(
    std::intptr_t nativeHandle, RttyFskSerialPin pin, std::string &error)
{
    error.clear();
    if (!validPin(pin)) {
        error = "Invalid RTTY FSK serial pin";
        return {};
    }
#if defined(__linux__)
    if (nativeHandle < 0 || nativeHandle > INT_MAX) {
        error = "Invalid RTTY FSK serial handle";
        return {};
    }
    const int fd = static_cast<int>(nativeHandle);
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0) {
        error = "RTTY FSK serial handle: " + std::error_code(errno, std::generic_category()).message();
        return {};
    }
    if ((flags & O_ACCMODE) == O_RDONLY) {
        error = "RTTY FSK serial handle is not writable";
        return {};
    }
    termios options{};
    if (::tcgetattr(fd, &options) < 0) {
        error = "RTTY FSK serial configuration: " + std::error_code(errno, std::generic_category()).message();
        return {};
    }
    if (pin == RttyFskSerialPin::Rts && (options.c_cflag & CRTSCTS)) {
        error = "RTTY FSK RTS is controlled by hardware flow control";
        return {};
    }
    int modemBits = 0;
    if (::ioctl(fd, TIOCMGET, &modemBits) < 0) {
        error = "RTTY FSK modem lines unavailable: " + std::error_code(errno, std::generic_category()).message();
        return {};
    }
    return std::make_unique<NativeSerialControl>(fd, pin);
#elif defined(_WIN32)
    const auto handle = reinterpret_cast<HANDLE>(nativeHandle);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        error = "Invalid RTTY FSK serial handle";
        return {};
    }
    DCB options{};
    options.DCBlength = sizeof(options);
    if (!GetCommState(handle, &options)) {
        error = "RTTY FSK serial configuration: "
            + std::error_code(static_cast<int>(GetLastError()), std::system_category()).message();
        return {};
    }
    if ((pin == RttyFskSerialPin::Rts
         && (options.fRtsControl == RTS_CONTROL_HANDSHAKE || options.fRtsControl == RTS_CONTROL_TOGGLE))
        || (pin == RttyFskSerialPin::Dtr && options.fDtrControl == DTR_CONTROL_HANDSHAKE)) {
        error = "RTTY FSK serial line is controlled by hardware flow control";
        return {};
    }
    return std::make_unique<NativeSerialControl>(handle, pin);
#else
    (void)nativeHandle;
    error = "RTTY FSK serial lines are unavailable on this platform";
    return {};
#endif
}

} // namespace logger
