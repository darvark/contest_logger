// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <memory>

class QLockFile;
class QByteArray;

namespace logger {

// One controller thread; all sessions must use the same existing local directory.
// The caller must independently verify hardware safety before acknowledgement.
// This does not control other TX software or protect against power loss.
class RttyTxSafetyGuard final {
public:
    explicit RttyTxSafetyGuard(QString directory);
    ~RttyTxSafetyGuard();
    RttyTxSafetyGuard(const RttyTxSafetyGuard &) = delete;
    RttyTxSafetyGuard &operator=(const RttyTxSafetyGuard &) = delete;

    bool acknowledgePhysicalSafety(QString &error);
    bool acquire(QString &error);
    bool finishClean(QString &error);

private:
    bool lock(QString &error);
    bool writeState(const QByteArray &state, QString &error);
    void unlock();

    QString m_directory;
    QString m_statePath;
    std::unique_ptr<QLockFile> m_lock;
};

} // namespace logger
