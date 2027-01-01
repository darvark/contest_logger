// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace logger {

enum class RttyBaudotVariant { Ita2, UsTty };

struct RttyBaudotMessage {
    std::string text;
    std::vector<std::uint8_t> codes;
};

struct RttyTextProgress {
    std::string text;
    std::size_t droppedCharacters = 0;
};

// Incremental decoding of output codes, with a bounded text buffer. It does
// not establish that the generated or submitted data was physically sent.
class RttyBaudotProgress final {
public:
    RttyBaudotProgress(RttyBaudotVariant variant, bool unshiftOnSpace);
    ~RttyBaudotProgress();
    RttyBaudotProgress(const RttyBaudotProgress &) = delete;
    RttyBaudotProgress &operator=(const RttyBaudotProgress &) = delete;
    void record(std::uint8_t code);
    RttyTextProgress take();
    // Reset shift state for a new transmission without dropping unread text.
    void reset(RttyBaudotVariant variant, bool unshiftOnSpace);
private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

// Validates the complete message before returning any codes. CRLF becomes LF;
// LF is encoded as Baudot CR LF. The returned text is not evidence of TX.
RttyBaudotMessage encodeRttyBaudot(const std::string &text, RttyBaudotVariant variant,
                                   bool unshiftOnSpace, int preambleLetters);

} // namespace logger
