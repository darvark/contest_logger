// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_baudot.h"

#include <cstddef>
#include <memory>
#include <string>

namespace logger {

struct RttyAfskConfig {
    double sampleRate = 12000.0;
    double baud = 45.45;
    double markHz = 2125.0;
    double shiftHz = 170.0;
    double stopBits = 1.5;
    double finalMarkBits = 1.0;
    float amplitude = 0.5f;
    int preambleLetters = 3;
    bool reverse = false;
    bool unshiftOnSpace = true;
    RttyBaudotVariant variant = RttyBaudotVariant::Ita2;
};

// Generates a finite waveform only; it does not operate audio, radio or PTT.
// All methods belong to one thread. Text is validated before any samples exist.
// Input is 1-1024 ASCII bytes: lowercase is uppercased, CRLF becomes LF, and
// unsupported characters are rejected. LF is encoded as Baudot CR followed by LF.
class RttyAfskWaveform final {
public:
    RttyAfskWaveform(const RttyAfskConfig &config, const std::string &text);
    ~RttyAfskWaveform();
    RttyAfskWaveform(const RttyAfskWaveform &) = delete;
    RttyAfskWaveform &operator=(const RttyAfskWaveform &) = delete;

    // Returns only produced samples; the caller must handle the rest of the buffer.
    std::size_t generate(float *samples, std::size_t capacity);
    bool finished() const;
    // Text whose Baudot code started in generated samples. This is not
    // confirmation that samples were submitted, played, or transmitted.
    RttyTextProgress takeGeneratedText();
    // Normalized, accepted input; not evidence that any audio was played.
    const std::string &acceptedText() const;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

// Streaming generator with LTRS diddle while idle. It does not own audio or PTT.
// Callers must serialize all access. Stopping sample generation is not an abort
// of an audio device or a guarantee that already queued samples were played.
class RttyAfskDiddleStream final {
public:
    explicit RttyAfskDiddleStream(const RttyAfskConfig &config);
    ~RttyAfskDiddleStream();
    RttyAfskDiddleStream(const RttyAfskDiddleStream &) = delete;
    RttyAfskDiddleStream &operator=(const RttyAfskDiddleStream &) = delete;

    // Appends atomically or throws without adding any of the text. Accepted
    // text is normalized, not an echo or confirmation of transmission.
    std::string append(const std::string &text);
    // Rejects further text and drains complete characters before final mark
    // and decay. It never waits for audio hardware.
    void requestFinish();
    std::size_t generate(float *samples, std::size_t capacity);
    bool finished() const;
    RttyTextProgress takeGeneratedText();

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace logger
