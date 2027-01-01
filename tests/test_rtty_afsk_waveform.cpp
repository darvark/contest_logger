// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_afsk_waveform.h"
#include "logger/rtty/rtty_decoder.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

template<typename Waveform>
std::vector<float> render(Waveform &waveform, std::size_t chunkSize)
{
    std::vector<float> output;
    std::vector<float> chunk(chunkSize);
    while (!waveform.finished() && output.size() < 5000000) {
        const auto count = waveform.generate(chunk.data(), chunk.size());
        output.insert(output.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(count));
    }
    return output;
}

double tonePower(const std::vector<float> &samples, std::size_t start, std::size_t count,
                 double frequency, double sampleRate)
{
    constexpr double pi = 3.14159265358979323846;
    double real = 0;
    double imag = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const double phase = 2 * pi * frequency * static_cast<double>(i) / sampleRate;
        real += samples[start + i] * std::cos(phase);
        imag += samples[start + i] * std::sin(phase);
    }
    return real * real + imag * imag;
}

} // namespace

class RttyAfskWaveformTest final : public QObject {
    Q_OBJECT
private slots:
    void roundTrip_data();
    void roundTrip();
    void framingAndFinalMark();
    void frameLength_data();
    void frameLength();
    void handlesBufferBoundaries();
    void rejectsUnsupportedInput();
    void streamsDiddleAndMessages();
    void finishesDiddleAtCharacterBoundary();
    void completesIdleDiddleBeforeMark_data();
    void completesIdleDiddleBeforeMark();
    void rejectsDiddleQueueOverflow();
    void reportsBoundedGeneratedText();
    void reportsFiniteGeneratedText();
};

void RttyAfskWaveformTest::reportsFiniteGeneratedText()
{
    logger::RttyAfskConfig config;
    config.baud = 75;
    logger::RttyAfskWaveform waveform(config, "a1\r\nb");
    QVERIFY(waveform.takeGeneratedText().text.empty());
    render(waveform, 4096);
    const auto progress = waveform.takeGeneratedText();
    QCOMPARE(progress.text, std::string("A1\nB"));
    QCOMPARE(progress.droppedCharacters, std::size_t(0));
}

void RttyAfskWaveformTest::streamsDiddleAndMessages()
{
    logger::RttyAfskConfig config;
    config.baud = 75;
    config.unshiftOnSpace = false;
    config.preambleLetters = 1;
    logger::RttyAfskDiddleStream stream(config);
    std::vector<float> samples(2400);
    QCOMPARE(stream.generate(samples.data(), samples.size()), samples.size());
    QVERIFY(!stream.finished());
    constexpr std::size_t bit = 160;
    QVERIFY(tonePower(samples, 0, bit, 2295, 12000)
            > tonePower(samples, 0, bit, 2125, 12000) * 4);
    QVERIFY(tonePower(samples, 2 * bit, bit, 2125, 12000)
            > tonePower(samples, 2 * bit, bit, 2295, 12000) * 4);
    QCOMPARE(stream.append("1"), std::string("1"));
    std::vector<float> interval(9000);
    QCOMPARE(stream.generate(interval.data(), interval.size()), interval.size());
    samples.insert(samples.end(), interval.begin(), interval.end());
    QCOMPARE(stream.append("2"), std::string("2"));
    stream.requestFinish();
    QVERIFY_EXCEPTION_THROWN(stream.append("3"), std::logic_error);
    const auto tail = render(stream, 377);
    QVERIFY(stream.finished());
    const auto progress = stream.takeGeneratedText();
    QCOMPARE(progress.text, std::string("12"));
    QCOMPARE(progress.droppedCharacters, std::size_t(0));
    QVERIFY(stream.takeGeneratedText().text.empty());
    samples.insert(samples.end(), tail.begin(), tail.end());
    samples.insert(samples.end(), 12000, 0.0f);
    logger::RttyDecoderConfig decoderConfig;
    decoderConfig.baud = 75;
    decoderConfig.unshiftOnSpace = false;
    decoderConfig.squelch = 0.1f;
    logger::RttyDecoder decoder(decoderConfig);
    std::string decoded;
    for (std::size_t pos = 0; pos < samples.size(); pos += 377)
        decoded += decoder.process(samples.data() + pos,
                                   std::min<std::size_t>(377, samples.size() - pos)).text;
    QCOMPARE(QString::fromStdString(decoded).trimmed(), QStringLiteral("12"));
}

void RttyAfskWaveformTest::reportsBoundedGeneratedText()
{
    logger::RttyAfskConfig config;
    config.sampleRate = 4000;
    config.baud = 100;
    config.markHz = 1275;
    logger::RttyAfskDiddleStream stream(config);
    std::vector<float> samples(400000);
    for (int i = 0; i < 5; ++i) {
        stream.append(std::string(1024, 'A'));
        QCOMPARE(stream.generate(samples.data(), samples.size()), samples.size());
    }
    const auto progress = stream.takeGeneratedText();
    QCOMPARE(progress.text, std::string(4096, 'A'));
    QCOMPARE(progress.droppedCharacters, std::size_t(1024));
    const auto empty = stream.takeGeneratedText();
    QVERIFY(empty.text.empty());
    QCOMPARE(empty.droppedCharacters, std::size_t(0));
}

void RttyAfskWaveformTest::finishesDiddleAtCharacterBoundary()
{
    logger::RttyAfskConfig config;
    config.baud = 75;
    logger::RttyAfskDiddleStream small(config);
    logger::RttyAfskDiddleStream large(config);
    std::vector<float> first(250), second(250);
    QCOMPARE(small.generate(first.data(), first.size()), first.size());
    QCOMPARE(large.generate(second.data(), second.size()), second.size());
    QCOMPARE(first, second);
    QCOMPARE(small.append("CQ"), std::string("CQ"));
    QCOMPARE(large.append("CQ"), std::string("CQ"));
    small.requestFinish();
    large.requestFinish();
    QVERIFY_EXCEPTION_THROWN(small.generate(nullptr, 1), std::invalid_argument);
    QCOMPARE(small.generate(nullptr, 0), std::size_t{0});
    const auto a = render(small, 37);
    const auto b = render(large, 8192);
    QVERIFY(small.finished());
    QVERIFY(large.finished());
    QVERIFY(a == b);
    QCOMPARE(a.back(), 0.0f);
    float untouched = 42;
    QCOMPARE(small.generate(&untouched, 1), std::size_t{0});
    QCOMPARE(untouched, 42.0f);

    logger::RttyDecoderConfig decoderConfig;
    decoderConfig.baud = 75;
    logger::RttyDecoder decoder(decoderConfig);
    first.insert(first.end(), a.begin(), a.end());
    first.insert(first.end(), 12000, 0.0f);
    std::string decoded;
    for (std::size_t pos = 0; pos < first.size(); pos += 377)
        decoded += decoder.process(first.data() + pos,
                                   std::min<std::size_t>(377, first.size() - pos)).text;
    QCOMPARE(QString::fromStdString(decoded).trimmed(), QStringLiteral("CQ"));
}

void RttyAfskWaveformTest::rejectsDiddleQueueOverflow()
{
    logger::RttyAfskConfig config;
    logger::RttyAfskDiddleStream stream(config);
    const std::string text(1024, 'A');
    QCOMPARE(stream.append(text), text);
    QCOMPARE(stream.append(text), text);
    QCOMPARE(stream.append(text), text);
    QVERIFY_EXCEPTION_THROWN(stream.append(text), std::length_error);
    QVERIFY_EXCEPTION_THROWN(stream.append("A@"), std::invalid_argument);
    QCOMPARE(stream.append("Z"), std::string("Z"));
    stream.requestFinish();
    QVERIFY_EXCEPTION_THROWN(stream.append("Z"), std::logic_error);
}

void RttyAfskWaveformTest::completesIdleDiddleBeforeMark_data()
{
    QTest::addColumn<double>("baud");
    QTest::addColumn<double>("stopBits");
    for (double baud : {45.45, 75.0}) {
        for (double stopBits : {1.0, 1.5, 2.0}) {
            const auto name = QStringLiteral("%1-%2").arg(baud).arg(stopBits).toUtf8();
            QTest::newRow(name.constData()) << baud << stopBits;
        }
    }
}

void RttyAfskWaveformTest::completesIdleDiddleBeforeMark()
{
    QFETCH(double, baud);
    QFETCH(double, stopBits);
    logger::RttyAfskConfig config;
    config.baud = baud;
    config.stopBits = stopBits;
    logger::RttyAfskDiddleStream reference(config);
    logger::RttyAfskDiddleStream stopping(config);
    const auto bit = static_cast<std::size_t>(config.sampleRate / baud);
    const auto frame = static_cast<std::size_t>(
        std::floor((6.0 + stopBits) * config.sampleRate / baud));
    std::vector<float> prefix(bit + bit / 2);
    QCOMPARE(stopping.generate(prefix.data(), prefix.size()), prefix.size());
    stopping.requestFinish();
    auto rest = render(stopping, 177);
    prefix.insert(prefix.end(), rest.begin(), rest.end());
    std::vector<float> expected(frame);
    QCOMPARE(reference.generate(expected.data(), expected.size()), expected.size());
    QVERIFY(std::equal(expected.begin(), expected.end(), prefix.begin()));
    QCOMPARE(prefix.back(), 0.0f);
    QVERIFY(tonePower(prefix, frame + 1, bit, 2125, 12000)
            > tonePower(prefix, frame + 1, bit, 2295, 12000) * 4);
}

void RttyAfskWaveformTest::roundTrip_data()
{
    QTest::addColumn<double>("sampleRate");
    QTest::addColumn<double>("baud");
    QTest::addColumn<double>("stopBits");
    QTest::addColumn<bool>("reverse");
    QTest::addColumn<bool>("usos");
    QTest::newRow("45.45-baud") << 12000.0 << 45.45 << 1.5 << false << true;
    QTest::newRow("75-reverse") << 12000.0 << 75.0 << 2.0 << true << false;
    QTest::newRow("48k") << 48000.0 << 45.45 << 1.5 << false << true;
}

void RttyAfskWaveformTest::roundTrip()
{
    QFETCH(double, sampleRate);
    QFETCH(double, baud);
    QFETCH(double, stopBits);
    QFETCH(bool, reverse);
    QFETCH(bool, usos);
    logger::RttyAfskConfig config;
    config.sampleRate = sampleRate;
    config.baud = baud;
    config.stopBits = stopBits;
    config.reverse = reverse;
    config.unshiftOnSpace = usos;
    config.amplitude = 0.3f;
    logger::RttyAfskWaveform waveform(config, "cq sp6mi 599 123");
    const auto samples = render(waveform, 377);
    QVERIFY(waveform.finished());
    QCOMPARE(waveform.acceptedText(), std::string("CQ SP6MI 599 123"));
    QVERIFY(!samples.empty());
    for (float sample : samples) {
        QVERIFY(std::isfinite(sample));
        QVERIFY(std::abs(sample) <= config.amplitude + 0.000001f);
    }
    QCOMPARE(samples.back(), 0.0f);

    logger::RttyDecoderConfig decoderConfig;
    decoderConfig.sampleRate = sampleRate;
    decoderConfig.baud = baud;
    decoderConfig.reverse = reverse;
    decoderConfig.unshiftOnSpace = usos;
    logger::RttyDecoder decoder(decoderConfig);
    std::string decoded;
    for (std::size_t position = 0; position < samples.size(); position += 512) {
        decoded += decoder.process(samples.data() + position,
                                   std::min<std::size_t>(512, samples.size() - position)).text;
    }
    QCOMPARE(QString::fromStdString(decoded).trimmed(), QStringLiteral("CQ SP6MI 599 123"));
}

void RttyAfskWaveformTest::framingAndFinalMark()
{
    logger::RttyAfskConfig config;
    config.sampleRate = 12000;
    config.baud = 75;
    config.markHz = 2100;
    config.shiftHz = 300;
    config.preambleLetters = 1;
    config.finalMarkBits = 1;
    logger::RttyAfskWaveform waveform(config, "A");
    const auto samples = render(waveform, 333);
    QVERIFY(waveform.finished());
    constexpr std::size_t bit = 160;
    QCOMPARE(samples.size(), std::size_t{3 * 1200 + bit + 48});
    const auto isMark = [&](std::size_t start) {
        return tonePower(samples, start, bit, 2100, 12000)
            > tonePower(samples, start, bit, 2400, 12000) * 4;
    };
    const auto isSpace = [&](std::size_t start) {
        return tonePower(samples, start, bit, 2400, 12000)
            > tonePower(samples, start, bit, 2100, 12000) * 4;
    };
    QVERIFY(isSpace(0));
    for (std::size_t i = 1; i <= 6; ++i) QVERIFY(isMark(i * bit));
    const std::size_t aStart = 15 * bit;
    QVERIFY(isSpace(aStart));
    QVERIFY(isMark(aStart + bit));
    QVERIFY(isMark(aStart + 2 * bit));
    QVERIFY(isSpace(aStart + 3 * bit));
    QVERIFY(isSpace(aStart + 4 * bit));
    QVERIFY(isSpace(aStart + 5 * bit));
    QVERIFY(isMark(aStart + 6 * bit));
    QVERIFY(isMark(3 * 1200));
    QCOMPARE(samples.back(), 0.0f);
}

void RttyAfskWaveformTest::frameLength_data()
{
    QTest::addColumn<double>("baud");
    QTest::addColumn<double>("stopBits");
    QTest::newRow("fractional-one") << 45.45 << 1.0;
    QTest::newRow("fractional-one-and-half") << 45.45 << 1.5;
    QTest::newRow("fractional-two") << 45.45 << 2.0;
    QTest::newRow("integer-one") << 75.0 << 1.0;
    QTest::newRow("integer-one-and-half") << 75.0 << 1.5;
    QTest::newRow("integer-two") << 75.0 << 2.0;
}

void RttyAfskWaveformTest::frameLength()
{
    QFETCH(double, baud);
    QFETCH(double, stopBits);
    logger::RttyAfskConfig config;
    config.sampleRate = 12000;
    config.baud = baud;
    config.stopBits = stopBits;
    config.preambleLetters = 1;
    config.finalMarkBits = 1.25;
    logger::RttyAfskWaveform waveform(config, "A");
    const auto samples = render(waveform, 197);
    QVERIFY(waveform.finished());
    const auto messageLength = static_cast<std::size_t>(
        std::floor(3 * (6 + stopBits) * config.sampleRate / baud));
    const auto markLength = static_cast<std::size_t>(
        std::ceil(config.finalMarkBits * config.sampleRate / baud));
    QCOMPARE(samples.size(), messageLength + markLength + std::size_t{48});
}

void RttyAfskWaveformTest::handlesBufferBoundaries()
{
    logger::RttyAfskConfig config;
    config.finalMarkBits = 1.25;
    logger::RttyAfskWaveform small(config, "ABC 123");
    logger::RttyAfskWaveform large(config, "ABC 123");
    QVERIFY(!small.finished());
    QCOMPARE(small.generate(nullptr, 0), std::size_t{0});
    QVERIFY_EXCEPTION_THROWN(small.generate(nullptr, 1), std::invalid_argument);
    const auto first = render(small, 37);
    const auto second = render(large, 8192);
    QVERIFY(small.finished());
    QVERIFY(large.finished());
    QVERIFY(first == second);
    QCOMPARE(first.back(), 0.0f);
    float untouched = 42;
    QCOMPARE(small.generate(&untouched, 1), std::size_t{0});
    QCOMPARE(untouched, 42.0f);
}

void RttyAfskWaveformTest::rejectsUnsupportedInput()
{
    logger::RttyAfskConfig config;
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, ""), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, std::string(1025, 'A')),
                             std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "A@B"), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "A\rB"), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "$"), std::invalid_argument);
    config.variant = logger::RttyBaudotVariant::UsTty;
    logger::RttyAfskWaveform supported(config, "$\r\n");
    QCOMPARE(supported.acceptedText(), std::string("$\n"));
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "+"), std::invalid_argument);
    config.sampleRate = 4000;
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "CQ"), std::invalid_argument);
    config.sampleRate = 12000;
    config.amplitude = std::numeric_limits<float>::quiet_NaN();
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "CQ"), std::invalid_argument);
    config.amplitude = 0.5f;
    config.variant = static_cast<logger::RttyBaudotVariant>(-1);
    QVERIFY_EXCEPTION_THROWN(logger::RttyAfskWaveform(config, "CQ"), std::invalid_argument);
}

QTEST_APPLESS_MAIN(RttyAfskWaveformTest)
#include "test_rtty_afsk_waveform.moc"
