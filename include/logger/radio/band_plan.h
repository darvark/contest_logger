// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include <QString>

#include <optional>

namespace logger {

struct BandFrequencyRange {
	qint64 lowerHz = 0;
	qint64 upperHz = 0;
};

QString bandForFrequency(qint64 hz);
std::optional<BandFrequencyRange> frequencyRangeForBand(const QString &band);

} // namespace logger
