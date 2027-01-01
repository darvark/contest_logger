// SPDX-License-Identifier: GPL-3.0-only
#include "logger/ui/native_rtty_settings.h"

#include <QCoreApplication>
#include <QSettings>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace logger {
namespace {
QString text(const char *source)
{
    return QCoreApplication::translate("logger::NativeRttySettings", source);
}

QString txModeId(RadioMode mode)
{
    switch (mode) {
    case RadioMode::Usb: return QStringLiteral("usb");
    case RadioMode::Lsb: return QStringLiteral("lsb");
    case RadioMode::PacketUsb: return QStringLiteral("packet-usb");
    case RadioMode::PacketLsb: return QStringLiteral("packet-lsb");
    default: return {};
    }
}

QVariantMap decoderProfile(const RttyDecoderConfig &decoder)
{
    return {{QStringLiteral("baud"), decoder.baud},
            {QStringLiteral("markHz"), decoder.markHz},
            {QStringLiteral("shiftHz"), decoder.shiftHz},
            {QStringLiteral("afcRangeHz"), decoder.afcRangeHz},
            {QStringLiteral("squelch"), static_cast<double>(decoder.squelch)},
            {QStringLiteral("reverse"), decoder.reverse},
            {QStringLiteral("afc"), decoder.afc},
            {QStringLiteral("atc"), decoder.atc},
            {QStringLiteral("unshiftOnSpace"), decoder.unshiftOnSpace}};
}

bool readDecoderProfile(const QVariant &value, RttyDecoderConfig &decoder)
{
    if (value.metaType().id() != QMetaType::QVariantMap) return false;
    const auto map = value.toMap();
    bool valid = true;
    const auto number = [&](const char *name) {
        bool ok = false;
        const double result = map.value(QLatin1String(name)).toDouble(&ok);
        valid &= ok && std::isfinite(result);
        return result;
    };
    const auto flag = [&](const char *name) {
        const auto result = map.value(QLatin1String(name));
        valid &= result.metaType().id() == QMetaType::Bool;
        return result.toBool();
    };
    decoder.baud = number("baud");
    decoder.markHz = number("markHz");
    decoder.shiftHz = number("shiftHz");
    decoder.afcRangeHz = number("afcRangeHz");
    decoder.squelch = static_cast<float>(number("squelch"));
    decoder.reverse = flag("reverse");
    decoder.afc = flag("afc");
    decoder.atc = flag("atc");
    decoder.unshiftOnSpace = flag("unshiftOnSpace");
    return valid;
}

void setDecoderSampleRate(RttyDecoderConfig &decoder, double sampleRate)
{
    if (sampleRate != 0) {
        decoder.sampleRate = sampleRate;
        return;
    }
    const double space = decoder.markHz + (decoder.reverse ? -decoder.shiftHz : decoder.shiftHz);
    const double high = std::max(decoder.markHz, space) + decoder.afcRangeHz;
    decoder.sampleRate = std::max(4000.0, std::floor(2.0 * high) + 1.0);
}
}

QString additionalRttyEngineId(RttyDecoderEngine engine)
{
    switch (engine) {
    case RttyDecoderEngine::MatchedNormal: return QStringLiteral("gtty-normal");
    case RttyDecoderEngine::Correlator: return QStringLiteral("gtty-correlator");
    case RttyDecoderEngine::Ml: return QStringLiteral("gtty-ml");
    case RttyDecoderEngine::Codec2: return QStringLiteral("gtty-codec2");
    case RttyDecoderEngine::Matched:
    case RttyDecoderEngine::MatchedSelective: return {};
    }
    return {};
}

QString additionalRttyEngineLabel(RttyDecoderEngine engine)
{
    switch (engine) {
    case RttyDecoderEngine::MatchedNormal: return QStringLiteral("GTTY Matched Normal");
    case RttyDecoderEngine::Correlator: return QStringLiteral("GTTY Correlator");
    case RttyDecoderEngine::Ml: return QStringLiteral("GTTY ML");
    case RttyDecoderEngine::Codec2: return QStringLiteral("GTTY codec2");
    case RttyDecoderEngine::Matched:
    case RttyDecoderEngine::MatchedSelective: return {};
    }
    return {};
}

std::vector<RttyDecoderEngine> selectableAdditionalRttyEngines()
{
    return {RttyDecoderEngine::MatchedNormal, RttyDecoderEngine::Correlator,
            RttyDecoderEngine::Ml, RttyDecoderEngine::Codec2};
}

bool validateNativeRttySettings(const NativeRttySettings &config, QString &error)
{
    error.clear();
    const auto &input = config.receiver.input;
    if (config.engine != QLatin1String("gtty-matched")
        || config.receiver.decoder.engine != RttyDecoderEngine::Matched) {
        error = text("Unsupported RTTY decoder engine.");
        return false;
    }
    if (input.deviceIndex < -1 || input.channel < -1 || input.channel > 255
        || !std::isfinite(input.sampleRate)
        || std::floor(input.sampleRate) != input.sampleRate
        || (input.sampleRate != 0 && (input.sampleRate < 4000 || input.sampleRate > 192000))
        || (input.deviceIndex >= 0 && (input.deviceName.empty() || input.hostApi.empty()))
        || (input.deviceIndex == -1 && (!input.deviceName.empty() || !input.hostApi.empty()))) {
        error = text("Invalid RTTY audio input settings.");
        return false;
    }
    try {
        std::vector<RttyDecoderEngine> profiles;
        for (auto profile : config.receiver.additionalDecoderConfigs) {
            if (additionalRttyEngineId(profile.engine).isEmpty()
                || std::find(profiles.begin(), profiles.end(), profile.engine) != profiles.end()) {
                error = text("Unsupported or duplicate RTTY decoder profile.");
                return false;
            }
            profiles.push_back(profile.engine);
            const auto engine = profile.engine;
            profile.engine = RttyDecoderEngine::Matched;
            profile.sampleRate = 192000;
            try {
                RttyDecoder validateProfile(profile);
            } catch (const std::invalid_argument &) {
                error = text("Invalid RTTY decoder profile: %1.").arg(additionalRttyEngineLabel(engine));
                return false;
            }
        }
        auto decoder = config.receiver.decoder;
        setDecoderSampleRate(decoder, input.sampleRate);
        RttyDecoder validate(decoder);
        std::vector<RttyDecoderEngine> checked{decoder.engine};
        for (const auto engine : config.receiver.additionalEngines) {
            if (additionalRttyEngineId(engine).isEmpty()
                || std::find(checked.begin(), checked.end(), engine) != checked.end()
                || !rttyDecoderEngineAvailable(engine)) {
                error = text("Unsupported or duplicate RTTY decoder engine.");
                return false;
            }
            checked.push_back(engine);
            decoder = config.receiver.decoder;
            const auto profile = std::find_if(config.receiver.additionalDecoderConfigs.begin(),
                                               config.receiver.additionalDecoderConfigs.end(),
                [engine](const RttyDecoderConfig &candidate) { return candidate.engine == engine; });
            if (profile != config.receiver.additionalDecoderConfigs.end()) decoder = *profile;
            decoder.engine = engine;
            setDecoderSampleRate(decoder, input.sampleRate);
            try {
                RttyDecoder validateAdditional(decoder);
            } catch (const std::invalid_argument &) {
                error = text("Invalid RTTY decoder profile: %1.").arg(additionalRttyEngineLabel(engine));
                return false;
            }
        }
    } catch (const std::invalid_argument &) {
        error = text("Invalid RTTY decoder settings; check baud and frequencies.");
        return false;
    } catch (const std::runtime_error &exception) {
        error = text("Could not initialize RTTY decoder: %1").arg(QString::fromLocal8Bit(exception.what()));
        return false;
    }
    return true;
}

bool loadNativeRttySettings(QSettings &settings, NativeRttySettings &config, QString &error)
{
    error.clear();
    const QString key = QStringLiteral("rtty/nativeRxConfig");
    if (!settings.contains(key)) {
        config = {};
        if (settings.status() == QSettings::NoError) return true;
        error = text("Could not read native RTTY settings.");
        return false;
    }
    const QVariant value = settings.value(key);
    if (settings.status() != QSettings::NoError || value.metaType().id() != QMetaType::QVariantMap) {
        error = text("Could not read native RTTY settings.");
        return false;
    }
    const QVariantMap map = value.toMap();
    NativeRttySettings result;
    auto &input = result.receiver.input;
    auto &decoder = result.receiver.decoder;
    bool valid = true;
    const auto stringValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        if (v.metaType().id() != QMetaType::QString) valid = false;
        return v.toString();
    };
    const auto intValue = [&](const char *name) {
        bool ok = false;
        const int result = map.value(QLatin1String(name)).toInt(&ok);
        valid &= ok;
        return result;
    };
    const auto doubleValue = [&](const char *name) {
        bool ok = false;
        const double result = map.value(QLatin1String(name)).toDouble(&ok);
        valid &= ok && std::isfinite(result);
        return result;
    };
    const auto boolValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        if (v.metaType().id() != QMetaType::Bool) valid = false;
        return v.toBool();
    };
    result.engine = stringValue("engine");
    if (map.contains(QStringLiteral("additionalEngines"))) {
        const QVariant value = map.value(QStringLiteral("additionalEngines"));
        if (value.metaType().id() != QMetaType::QStringList) {
            valid = false;
        } else {
            for (const auto &id : value.toStringList()) {
                const auto engines = selectableAdditionalRttyEngines();
                const auto found = std::find_if(engines.begin(), engines.end(),
                    [&](RttyDecoderEngine candidate) { return additionalRttyEngineId(candidate) == id; });
                if (found == engines.end()) {
                    error = text("Unsupported RTTY decoder engine.");
                    return false;
                }
                result.receiver.additionalEngines.push_back(*found);
            }
        }
    }
    if (map.contains(QStringLiteral("decoderProfiles"))) {
        const auto value = map.value(QStringLiteral("decoderProfiles"));
        if (value.metaType().id() != QMetaType::QVariantMap) {
            valid = false;
        } else {
            const auto profiles = value.toMap();
            const auto engines = selectableAdditionalRttyEngines();
            for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
                const auto found = std::find_if(engines.begin(), engines.end(),
                    [&](RttyDecoderEngine candidate) { return additionalRttyEngineId(candidate) == it.key(); });
                if (found == engines.end()) {
                    error = text("Unsupported or duplicate RTTY decoder profile.");
                    return false;
                }
                RttyDecoderConfig profile;
                profile.engine = *found;
                valid &= readDecoderProfile(it.value(), profile);
                result.receiver.additionalDecoderConfigs.push_back(profile);
            }
        }
    }
    input.deviceIndex = intValue("deviceIndex");
    input.deviceName = stringValue("deviceName").toStdString();
    input.hostApi = stringValue("hostApi").toStdString();
    input.channel = intValue("channel");
    input.sampleRate = doubleValue("sampleRate");
    decoder.baud = doubleValue("baud");
    decoder.markHz = doubleValue("markHz");
    decoder.shiftHz = doubleValue("shiftHz");
    decoder.afcRangeHz = doubleValue("afcRangeHz");
    decoder.squelch = static_cast<float>(doubleValue("squelch"));
    decoder.reverse = boolValue("reverse");
    decoder.afc = boolValue("afc");
    decoder.atc = boolValue("atc");
    decoder.unshiftOnSpace = boolValue("unshiftOnSpace");
    if (!valid) {
        error = text("Native RTTY settings are incomplete or invalid.");
        return false;
    }
    if (!validateNativeRttySettings(result, error)) return false;
    config = std::move(result);
    return true;
}

bool saveNativeRttySettings(QSettings &settings, const NativeRttySettings &config, QString &error)
{
    if (!validateNativeRttySettings(config, error)) return false;
    const auto &input = config.receiver.input;
    const auto &decoder = config.receiver.decoder;
    QStringList additionalEngines;
    for (const auto engine : config.receiver.additionalEngines)
        additionalEngines.append(additionalRttyEngineId(engine));
    QVariantMap profiles;
    for (const auto &profile : config.receiver.additionalDecoderConfigs)
        profiles.insert(additionalRttyEngineId(profile.engine), decoderProfile(profile));
    const QVariantMap map{
        {QStringLiteral("engine"), config.engine},
        {QStringLiteral("additionalEngines"), additionalEngines},
        {QStringLiteral("decoderProfiles"), profiles},
        {QStringLiteral("deviceIndex"), input.deviceIndex},
        {QStringLiteral("deviceName"), QString::fromStdString(input.deviceName)},
        {QStringLiteral("hostApi"), QString::fromStdString(input.hostApi)},
        {QStringLiteral("channel"), input.channel},
        {QStringLiteral("sampleRate"), input.sampleRate},
        {QStringLiteral("baud"), decoder.baud},
        {QStringLiteral("markHz"), decoder.markHz},
        {QStringLiteral("shiftHz"), decoder.shiftHz},
        {QStringLiteral("afcRangeHz"), decoder.afcRangeHz},
        {QStringLiteral("squelch"), static_cast<double>(decoder.squelch)},
        {QStringLiteral("reverse"), decoder.reverse},
        {QStringLiteral("afc"), decoder.afc},
        {QStringLiteral("atc"), decoder.atc},
        {QStringLiteral("unshiftOnSpace"), decoder.unshiftOnSpace},
    };
    const QString key = QStringLiteral("rtty/nativeRxConfig");
    const bool existed = settings.contains(key);
    const QVariant previous = settings.value(key);
    settings.setValue(key, map);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (existed) settings.setValue(key, previous);
        else settings.remove(key);
        settings.sync();
        error = text("Could not save native RTTY settings.");
        return false;
    }
    return true;
}

bool validateNativeRttyTxSettings(const NativeRttyTxSettings &config, QString &error)
{
    const auto &session = config.session;
    if (!validateRttyAfskSessionTiming(session, error)) return false;
    const auto &output = session.audio.output;
    std::string outputError;
    if (!validateRttyAudioOutputConfig(output, outputError)
        || std::floor(output.sampleRate) != output.sampleRate
        || output.sampleRate != session.audio.waveform.sampleRate
        || (output.deviceIndex == -1 && (!output.deviceName.empty() || !output.hostApi.empty()))) {
        error = text("Invalid RTTY audio output settings.");
        return false;
    }
    try {
        RttyAfskWaveform validate(session.audio.waveform, "E");
    } catch (const std::invalid_argument &) {
        error = text("Invalid RTTY AFSK settings; check baud and frequencies.");
        return false;
    } catch (const std::runtime_error &exception) {
        error = text("Could not initialize RTTY modulator: %1")
                    .arg(QString::fromLocal8Bit(exception.what()));
        return false;
    }
    return true;
}

bool loadNativeRttyTxSettings(QSettings &settings, NativeRttyTxSettings &config, QString &error)
{
    error.clear();
    const QString key = QStringLiteral("rtty/nativeTxConfig");
    if (!settings.contains(key)) {
        if (settings.status() != QSettings::NoError) {
            error = text("Could not read native RTTY TX settings.");
            return false;
        }
        config = {};
        return true;
    }
    const QVariant value = settings.value(key);
    if (settings.status() != QSettings::NoError || value.metaType().id() != QMetaType::QVariantMap) {
        error = text("Could not read native RTTY TX settings.");
        return false;
    }
    const auto map = value.toMap();
    bool valid = true;
    const auto stringValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        if (v.metaType().id() != QMetaType::QString) valid = false;
        return v.toString();
    };
    const auto intValue = [&](const char *name) {
        bool ok = false;
        bool doubleOk = false;
        const auto value = map.value(QLatin1String(name));
        const int result = value.toInt(&ok);
        const double exact = value.toDouble(&doubleOk);
        valid &= ok && doubleOk && std::isfinite(exact) && exact == result;
        return result;
    };
    const auto doubleValue = [&](const char *name) {
        bool ok = false;
        const double result = map.value(QLatin1String(name)).toDouble(&ok);
        valid &= ok && std::isfinite(result);
        return result;
    };
    const auto boolValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        if (v.metaType().id() != QMetaType::Bool) valid = false;
        return v.toBool();
    };
    NativeRttyTxSettings result;
    auto &session = result.session;
    auto &output = session.audio.output;
    auto &waveform = session.audio.waveform;
    output.deviceIndex = intValue("deviceIndex");
    output.deviceName = stringValue("deviceName").toStdString();
    output.hostApi = stringValue("hostApi").toStdString();
    output.channel = intValue("channel");
    output.sampleRate = doubleValue("sampleRate");
    waveform.sampleRate = output.sampleRate;
    waveform.baud = doubleValue("baud");
    waveform.markHz = doubleValue("markHz");
    waveform.shiftHz = doubleValue("shiftHz");
    waveform.stopBits = doubleValue("stopBits");
    waveform.finalMarkBits = doubleValue("finalMarkBits");
    waveform.amplitude = static_cast<float>(doubleValue("amplitude"));
    waveform.preambleLetters = intValue("preambleLetters");
    waveform.reverse = boolValue("reverse");
    waveform.unshiftOnSpace = boolValue("unshiftOnSpace");
    const QString variant = stringValue("variant");
    if (variant == QLatin1String("ita2")) waveform.variant = RttyBaudotVariant::Ita2;
    else if (variant == QLatin1String("ustty")) waveform.variant = RttyBaudotVariant::UsTty;
    else valid = false;
    const QString mode = stringValue("mode");
    if (mode == QLatin1String("usb")) session.mode = RadioMode::Usb;
    else if (mode == QLatin1String("lsb")) session.mode = RadioMode::Lsb;
    else if (mode == QLatin1String("packet-usb")) session.mode = RadioMode::PacketUsb;
    else if (mode == QLatin1String("packet-lsb")) session.mode = RadioMode::PacketLsb;
    else valid = false;
    session.leadMs = intValue("leadMs");
    session.tailMs = intValue("tailMs");
    session.commandTimeoutMs = intValue("commandTimeoutMs");
    session.maxPttMs = intValue("maxPttMs");
    if (!valid) {
        error = text("Native RTTY TX settings are incomplete or invalid.");
        return false;
    }
    if (!validateNativeRttyTxSettings(result, error)) return false;
    config = std::move(result);
    return true;
}

bool saveNativeRttyTxSettings(QSettings &settings, const NativeRttyTxSettings &config, QString &error)
{
    if (!validateNativeRttyTxSettings(config, error)) return false;
    const auto &session = config.session;
    const auto &output = session.audio.output;
    const auto &waveform = session.audio.waveform;
    const QVariantMap map{
        {QStringLiteral("deviceIndex"), output.deviceIndex},
        {QStringLiteral("deviceName"), QString::fromStdString(output.deviceName)},
        {QStringLiteral("hostApi"), QString::fromStdString(output.hostApi)},
        {QStringLiteral("channel"), output.channel},
        {QStringLiteral("sampleRate"), output.sampleRate},
        {QStringLiteral("baud"), waveform.baud},
        {QStringLiteral("markHz"), waveform.markHz},
        {QStringLiteral("shiftHz"), waveform.shiftHz},
        {QStringLiteral("stopBits"), waveform.stopBits},
        {QStringLiteral("finalMarkBits"), waveform.finalMarkBits},
        {QStringLiteral("amplitude"), static_cast<double>(waveform.amplitude)},
        {QStringLiteral("preambleLetters"), waveform.preambleLetters},
        {QStringLiteral("reverse"), waveform.reverse},
        {QStringLiteral("unshiftOnSpace"), waveform.unshiftOnSpace},
        {QStringLiteral("variant"), waveform.variant == RttyBaudotVariant::Ita2
             ? QStringLiteral("ita2") : QStringLiteral("ustty")},
        {QStringLiteral("mode"), txModeId(session.mode)},
        {QStringLiteral("leadMs"), session.leadMs},
        {QStringLiteral("tailMs"), session.tailMs},
        {QStringLiteral("commandTimeoutMs"), session.commandTimeoutMs},
        {QStringLiteral("maxPttMs"), session.maxPttMs},
    };
    const QString key = QStringLiteral("rtty/nativeTxConfig");
    const bool existed = settings.contains(key);
    const QVariant previous = settings.value(key);
    settings.setValue(key, map);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (existed) settings.setValue(key, previous);
        else settings.remove(key);
        settings.sync();
        error = text("Could not save native RTTY TX settings.");
        return false;
    }
    return true;
}

bool validateNativeRttyFskSettings(const NativeRttyFskSettings &config, QString &error)
{
    error.clear();
    const auto &session = config.session;
    if (config.path.trimmed().isEmpty() || config.path.contains(QChar::Null)
        || (config.output != NativeRttyFskOutput::Dtr
            && config.output != NativeRttyFskOutput::Rts
            && config.output != NativeRttyFskOutput::Uart)) {
        error = text("Invalid RTTY FSK port or output.");
        return false;
    }
    if (!validateRttyFskSessionTiming(session, error)) return false;
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(session.maxLateness);
    if (!std::isfinite(session.baud) || session.baud < 30 || session.baud > 100
        || micros.count() < 1 || micros.count() > 16666
        || micros != session.maxLateness
        || (config.output != NativeRttyFskOutput::Uart
            && std::chrono::duration<double>(session.maxLateness).count() >= 0.5 / session.baud)) {
        error = text("Invalid RTTY FSK timing.");
        return false;
    }
    try {
        RttyFskFrame validate(session.frame, "E");
    } catch (const std::invalid_argument &) {
        error = text("Invalid RTTY FSK Baudot settings.");
        return false;
    }
    return true;
}

bool loadNativeRttyFskSettings(QSettings &settings, NativeRttyFskSettings &config, QString &error)
{
    error.clear();
    const QString key = QStringLiteral("rtty/nativeFskConfig");
    if (!settings.contains(key)) {
        if (settings.status() != QSettings::NoError) {
            error = text("Could not read native RTTY FSK settings.");
            return false;
        }
        config = {};
        return true;
    }
    const auto value = settings.value(key);
    if (settings.status() != QSettings::NoError || value.metaType().id() != QMetaType::QVariantMap) {
        error = text("Could not read native RTTY FSK settings.");
        return false;
    }
    const auto map = value.toMap();
    bool valid = true;
    const auto stringValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        valid &= v.metaType().id() == QMetaType::QString;
        return v.toString();
    };
    const auto intValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        bool ok = false;
        bool exactOk = false;
        const int result = v.toInt(&ok);
        const double exact = v.toDouble(&exactOk);
        valid &= ok && exactOk && std::isfinite(exact) && exact == result;
        return result;
    };
    const auto doubleValue = [&](const char *name) {
        bool ok = false;
        const double result = map.value(QLatin1String(name)).toDouble(&ok);
        valid &= ok && std::isfinite(result);
        return result;
    };
    const auto boolValue = [&](const char *name) {
        const auto v = map.value(QLatin1String(name));
        valid &= v.metaType().id() == QMetaType::Bool;
        return v.toBool();
    };
    NativeRttyFskSettings result;
    result.path = stringValue("path");
    const auto output = stringValue("output");
    if (output == QLatin1String("dtr")) result.output = NativeRttyFskOutput::Dtr;
    else if (output == QLatin1String("rts")) result.output = NativeRttyFskOutput::Rts;
    else if (output == QLatin1String("uart")) result.output = NativeRttyFskOutput::Uart;
    else valid = false;
    result.markAsserted = boolValue("markAsserted");
    auto &session = result.session;
    session.baud = doubleValue("baud");
    session.frame.stopBits = doubleValue("stopBits");
    session.frame.preambleLetters = intValue("preambleLetters");
    session.frame.unshiftOnSpace = boolValue("unshiftOnSpace");
    const auto variant = stringValue("variant");
    if (variant == QLatin1String("ita2")) session.frame.variant = RttyBaudotVariant::Ita2;
    else if (variant == QLatin1String("ustty")) session.frame.variant = RttyBaudotVariant::UsTty;
    else valid = false;
    const auto mode = stringValue("mode");
    if (mode == QLatin1String("rtty")) session.mode = RadioMode::Rtty;
    else if (mode == QLatin1String("rtty-reverse")) session.mode = RadioMode::RttyReverse;
    else valid = false;
    session.maxLateness = std::chrono::microseconds(intValue("maxLatenessUs"));
    session.leadMs = intValue("leadMs");
    session.tailMs = intValue("tailMs");
    session.commandTimeoutMs = intValue("commandTimeoutMs");
    session.maxPttMs = intValue("maxPttMs");
    if (!valid) {
        error = text("Native RTTY FSK settings are incomplete or invalid.");
        return false;
    }
    if (!validateNativeRttyFskSettings(result, error)) return false;
    config = std::move(result);
    return true;
}

bool saveNativeRttyFskSettings(QSettings &settings, const NativeRttyFskSettings &config, QString &error)
{
    if (!validateNativeRttyFskSettings(config, error)) return false;
    const auto &s = config.session;
    const QString output = config.output == NativeRttyFskOutput::Dtr ? QStringLiteral("dtr")
        : config.output == NativeRttyFskOutput::Rts ? QStringLiteral("rts") : QStringLiteral("uart");
    const QVariantMap map{
        {QStringLiteral("path"), config.path},
        {QStringLiteral("output"), output},
        {QStringLiteral("markAsserted"), config.markAsserted},
        {QStringLiteral("baud"), s.baud},
        {QStringLiteral("stopBits"), s.frame.stopBits},
        {QStringLiteral("preambleLetters"), s.frame.preambleLetters},
        {QStringLiteral("unshiftOnSpace"), s.frame.unshiftOnSpace},
        {QStringLiteral("variant"), s.frame.variant == RttyBaudotVariant::Ita2
             ? QStringLiteral("ita2") : QStringLiteral("ustty")},
        {QStringLiteral("mode"), s.mode == RadioMode::Rtty
             ? QStringLiteral("rtty") : QStringLiteral("rtty-reverse")},
        {QStringLiteral("maxLatenessUs"), static_cast<int>(
             std::chrono::duration_cast<std::chrono::microseconds>(s.maxLateness).count())},
        {QStringLiteral("leadMs"), s.leadMs},
        {QStringLiteral("tailMs"), s.tailMs},
        {QStringLiteral("commandTimeoutMs"), s.commandTimeoutMs},
        {QStringLiteral("maxPttMs"), s.maxPttMs},
    };
    const QString key = QStringLiteral("rtty/nativeFskConfig");
    const bool existed = settings.contains(key);
    const QVariant previous = settings.value(key);
    settings.setValue(key, map);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (existed) settings.setValue(key, previous);
        else settings.remove(key);
        settings.sync();
        error = text("Could not save native RTTY FSK settings.");
        return false;
    }
    return true;
}

} // namespace logger
