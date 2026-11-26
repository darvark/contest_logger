// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include <QDateTime>

namespace logger {

inline constexpr qint64 StationOperatingStateStaleAfterMs = 45'000;

inline bool isStationOperatingStateStale(
    const QDateTime &updatedUtc, const QDateTime &nowUtc)
{
    return updatedUtc.isValid()
        && updatedUtc.msecsTo(nowUtc) > StationOperatingStateStaleAfterMs;
}

} // namespace logger
