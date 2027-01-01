// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_baudot.h"

#include "core/baudot.h"

#include <stdexcept>
#include <utility>

namespace logger {

class RttyBaudotProgress::Impl {
public:
    Impl(RttyBaudotVariant variant, bool unshiftOnSpace)
        : decoder(variant == RttyBaudotVariant::Ita2
                      ? gtty::BaudotVariant::ITA2 : gtty::BaudotVariant::USTTY)
    {
        reset(variant, unshiftOnSpace);
    }
    void reset(RttyBaudotVariant variant, bool unshiftOnSpace)
    {
        if (variant != RttyBaudotVariant::Ita2 && variant != RttyBaudotVariant::UsTty)
            throw std::invalid_argument("Invalid RTTY Baudot variant");
        decoder.setVariant(variant == RttyBaudotVariant::Ita2
                               ? gtty::BaudotVariant::ITA2 : gtty::BaudotVariant::USTTY);
        decoder.reset();
        decoder.setUnshiftOnSpace(unshiftOnSpace);
    }
    gtty::BaudotDecoder decoder;
    RttyTextProgress progress;
};

RttyBaudotProgress::RttyBaudotProgress(RttyBaudotVariant variant, bool unshiftOnSpace)
    : m_impl(std::make_unique<Impl>(variant, unshiftOnSpace))
{
}

RttyBaudotProgress::~RttyBaudotProgress() = default;

void RttyBaudotProgress::record(std::uint8_t code)
{
    if (code > 31) throw std::invalid_argument("Invalid RTTY Baudot code");
    const auto character = m_impl->decoder.decode(code);
    if (!character || *character == '\r') return;
    if (m_impl->progress.text.size() < 4096) m_impl->progress.text.push_back(*character);
    else ++m_impl->progress.droppedCharacters;
}

RttyTextProgress RttyBaudotProgress::take()
{
    return std::exchange(m_impl->progress, {});
}

void RttyBaudotProgress::reset(RttyBaudotVariant variant, bool unshiftOnSpace)
{
    m_impl->reset(variant, unshiftOnSpace);
}

RttyBaudotMessage encodeRttyBaudot(const std::string &text, RttyBaudotVariant variant,
                                   bool unshiftOnSpace, int preambleLetters)
{
    if (text.empty() || text.size() > 1024 || preambleLetters < 0 || preambleLetters > 10
        || (variant != RttyBaudotVariant::Ita2 && variant != RttyBaudotVariant::UsTty)) {
        throw std::invalid_argument("Invalid RTTY text or Baudot configuration");
    }

    const auto baudotVariant = variant == RttyBaudotVariant::Ita2
        ? gtty::BaudotVariant::ITA2 : gtty::BaudotVariant::USTTY;
    gtty::BaudotEncoder encoder(baudotVariant);
    encoder.setUnshiftOnSpace(unshiftOnSpace);
    RttyBaudotMessage message;
    message.codes.assign(static_cast<std::size_t>(preambleLetters), gtty::baudot::LTRS);
    for (std::size_t i = 0; i < text.size(); ++i) {
        unsigned char character = static_cast<unsigned char>(text[i]);
        if (character == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
            continue;
        if (character != '\n' && (character < 0x20 || character > 0x7e))
            throw std::invalid_argument("RTTY text contains an unsupported character");
        if (character >= 'a' && character <= 'z') character -= 'a' - 'A';
        const auto codes = encoder.encode(static_cast<char>(character));
        if (codes.empty())
            throw std::invalid_argument("RTTY text contains an unsupported character");
        message.text.push_back(static_cast<char>(character));
        message.codes.insert(message.codes.end(), codes.begin(), codes.end());
    }
    return message;
}

} // namespace logger
