// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QtGlobal>

namespace logger {

// Controller-thread only. This gate covers participating logger paths, not
// other processes, independent keyers, hardware PTT or physical RF state.
class RttyTxGate final {
public:
    bool noteLegacyUse(QString &error);
    bool legacyAllowed(QString &error) const;
    bool acquireNative(quint64 owner, QString &error);
    // A caller may report settled only after all issued operations have returned
    // and cleanup has succeeded. Unknown or still-running operations latch it.
    bool releaseNative(quint64 owner, bool settled, QString &error);

private:
    quint64 m_owner = 0;
    bool m_legacyUsed = false;
    bool m_fault = false;
};

} // namespace logger
