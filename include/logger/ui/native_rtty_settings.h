// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_audio_receiver.h"
#include "logger/rtty/rtty_afsk_session.h"

#include <QString>

class QSettings;

namespace logger {

struct NativeRttySettings {
    QString engine = QStringLiteral("gtty-matched");
    RttyAudioReceiverConfig receiver;
};

struct NativeRttyTxSettings {
    RttyAfskSessionConfig session;
};

enum class NativeRttyFskOutput { Dtr, Rts, Uart };

struct NativeRttyFskSettings {
    QString path;
    NativeRttyFskOutput output = NativeRttyFskOutput::Dtr;
    bool markAsserted = false;
    RttyFskSessionConfig session;
};

QString additionalRttyEngineId(RttyDecoderEngine engine);
QString additionalRttyEngineLabel(RttyDecoderEngine engine);
std::vector<RttyDecoderEngine> selectableAdditionalRttyEngines();

bool validateNativeRttySettings(const NativeRttySettings &config, QString &error);
bool loadNativeRttySettings(QSettings &settings, NativeRttySettings &config, QString &error);
bool saveNativeRttySettings(QSettings &settings, const NativeRttySettings &config, QString &error);
bool validateNativeRttyTxSettings(const NativeRttyTxSettings &config, QString &error);
bool loadNativeRttyTxSettings(QSettings &settings, NativeRttyTxSettings &config, QString &error);
bool saveNativeRttyTxSettings(QSettings &settings, const NativeRttyTxSettings &config, QString &error);
bool validateNativeRttyFskSettings(const NativeRttyFskSettings &config, QString &error);
bool loadNativeRttyFskSettings(QSettings &settings, NativeRttyFskSettings &config, QString &error);
bool saveNativeRttyFskSettings(QSettings &settings, const NativeRttyFskSettings &config, QString &error);

} // namespace logger
