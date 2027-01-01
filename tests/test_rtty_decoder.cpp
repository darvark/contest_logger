// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_decoder.h"

#include "core/baudot.h"
#include "core/modem/rtty_modulator.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

class RttyDecoderTest final : public QObject {
    Q_OBJECT
private slots:
    void decodesStream_data();
    void decodesStream();
    void rejectsInvalidInput();
};

void RttyDecoderTest::decodesStream_data()
{
    QTest::addColumn<bool>("reverse");
    QTest::addColumn<double>("baud");
    QTest::addColumn<double>("sampleRate");
    QTest::addColumn<int>("engine");
    const auto row = [](const char *name, bool reverse, double baud, double sampleRate,
                        logger::RttyDecoderEngine engine) {
        QTest::newRow(name) << reverse << baud << sampleRate << static_cast<int>(engine);
    };
    using E = logger::RttyDecoderEngine;
    row("legacy", false, 45.45, 12000, E::Matched);
    row("legacy-reverse-75", true, 75, 12000, E::Matched);
    row("legacy-48k", false, 45.45, 48000, E::Matched);
    row("normal", false, 45.45, 12000, E::MatchedNormal);
    row("selective", false, 45.45, 12000, E::MatchedSelective);
    row("correlator", false, 45.45, 12000, E::Correlator);
    row("correlator-reverse", true, 75, 12000, E::Correlator);
    row("ml", false, 45.45, 12000, E::Ml);
    row("ml-reverse", true, 75, 12000, E::Ml);
    if (logger::rttyDecoderEngineAvailable(E::Codec2)) {
        row("codec2", false, 45.45, 12000, E::Codec2);
        row("codec2-reverse", true, 75, 12000, E::Codec2);
    }
}

void RttyDecoderTest::decodesStream()
{
    QFETCH(bool, reverse);
    QFETCH(double, baud);
    QFETCH(double, sampleRate);
    QFETCH(int, engine);

    gtty::RttyParams params;
    params.reverse = reverse;
    params.baud = baud;
    gtty::RttyModulator modulator(sampleRate, params);
    modulator.setIdleMode(gtty::RttyModulator::Idle::Silence);
    gtty::BaudotEncoder encoder;
    for (int i = 0; i < 3; ++i) {
        QVERIFY(modulator.queueCode(gtty::baudot::LTRS));
    }
    for (const auto code : encoder.encode("CQ SP6MI 599 123")) {
        QVERIFY(modulator.queueCode(code));
    }
    QVERIFY(modulator.queueCode(gtty::baudot::LTRS));
    std::vector<float> signal(static_cast<std::size_t>(sampleRate * 0.3), 0.0f);
    std::vector<float> block(512);
    while (modulator.pending() > 0 || modulator.busy()) {
        modulator.generate(block.data(), block.size());
        signal.insert(signal.end(), block.begin(), block.end());
    }
    signal.insert(signal.end(), static_cast<std::size_t>(sampleRate), 0.0f);

    logger::RttyDecoderConfig config;
    config.reverse = reverse;
    config.engine = static_cast<logger::RttyDecoderEngine>(engine);
    config.baud = baud;
    config.sampleRate = sampleRate;
    logger::RttyDecoder decoder(config);
    for (int pass = 0; pass < 2; ++pass) {
        std::string text;
        bool hasScopeSignal = false;
        for (std::size_t pos = 0; pos < signal.size(); pos += 377) {
            const auto result = decoder.process(signal.data() + pos,
                                                 std::min<std::size_t>(377, signal.size() - pos));
            text += result.text;
            hasScopeSignal |= std::any_of(result.scope.begin(), result.scope.end(),
                                         [](const logger::RttyScopePoint &point) {
                                             return std::abs(point.x) > 0.01f
                                                 || std::abs(point.y) > 0.01f;
                                         });
        }
        QCOMPARE(QString::fromStdString(text).trimmed(), QStringLiteral("CQ SP6MI 599 123"));
        QVERIFY(hasScopeSignal);
        decoder.reset();
        QVERIFY(decoder.process(nullptr, 0).text.empty());
    }
}

void RttyDecoderTest::rejectsInvalidInput()
{
    logger::RttyDecoderConfig config;
    config.sampleRate = 4000.0;
    QVERIFY_EXCEPTION_THROWN(logger::RttyDecoder decoder(config), std::invalid_argument);

    logger::RttyDecoder decoder({});
    QVERIFY_EXCEPTION_THROWN(decoder.process(nullptr, 1), std::invalid_argument);
    const float bad = std::numeric_limits<float>::quiet_NaN();
    QVERIFY_EXCEPTION_THROWN(decoder.process(&bad, 1), std::invalid_argument);
    config = {};
    config.engine = logger::RttyDecoderEngine::Correlator;
    config.sampleRate = 192000;
    QVERIFY_EXCEPTION_THROWN(logger::RttyDecoder{config}, std::invalid_argument);
    config.engine = static_cast<logger::RttyDecoderEngine>(-1);
    QVERIFY_EXCEPTION_THROWN(logger::RttyDecoder{config}, std::invalid_argument);
    config = {};
    config.engine = logger::RttyDecoderEngine::Codec2;
    config.sampleRate = 48000;
    config.markHz = 10000;
    QVERIFY_EXCEPTION_THROWN(logger::RttyDecoder{config}, std::invalid_argument);
}

QTEST_APPLESS_MAIN(RttyDecoderTest)
#include "test_rtty_decoder.moc"
