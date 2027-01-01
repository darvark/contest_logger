// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_tx_gate.h"

#include <QCoreApplication>

namespace logger {
namespace {
QString text(const char *source)
{
    return QCoreApplication::translate("logger::RttyTxGate", source);
}
}

bool RttyTxGate::legacyAllowed(QString &error) const
{
    error.clear();
    if (m_owner || m_fault) {
        error = text("CW and GTTY are blocked while native RTTY TX is reserved or unsafe.");
        return false;
    }
    return true;
}

bool RttyTxGate::noteLegacyUse(QString &error)
{
    if (!legacyAllowed(error)) return false;
    m_legacyUsed = true;
    return true;
}

bool RttyTxGate::acquireNative(quint64 owner, QString &error)
{
    error.clear();
    if (!owner || m_owner || m_fault) {
        error = text("Native RTTY TX is already reserved or requires recovery.");
        return false;
    }
    if (m_legacyUsed) {
        error = text("CW or GTTY was used in this process; restart and verify physical safety before native TX.");
        return false;
    }
    m_owner = owner;
    return true;
}

bool RttyTxGate::releaseNative(quint64 owner, bool settled, QString &error)
{
    error.clear();
    if (!owner || owner != m_owner || m_fault) {
        error = text("Native RTTY TX reservation cannot be released.");
        return false;
    }
    if (!settled) {
        m_fault = true;
        error = text("Native RTTY TX cleanup is uncertain; restart and verify physical safety.");
        return false;
    }
    m_owner = 0;
    return true;
}

} // namespace logger
