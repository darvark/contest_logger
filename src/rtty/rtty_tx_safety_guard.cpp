// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_tx_safety_guard.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>

#include <utility>

namespace logger {
namespace {

const QByteArray cleanState("RTTY-TX-CLEAN-1\n");
const QByteArray activeState("RTTY-TX-ACTIVE-1\n");

QString text(const char *source)
{
    return QCoreApplication::translate("logger::RttyTxSafetyGuard", source);
}

} // namespace

RttyTxSafetyGuard::RttyTxSafetyGuard(QString directory)
    : m_directory(std::move(directory))
{
}

RttyTxSafetyGuard::~RttyTxSafetyGuard() = default;

bool RttyTxSafetyGuard::lock(QString &error)
{
    error.clear();
    if (m_lock) {
        error = text("RTTY TX safety guard is already held.");
        return false;
    }
    const QFileInfo directory(m_directory);
    const QString canonical = directory.canonicalFilePath();
    if (!directory.isAbsolute() || !directory.isDir() || canonical.isEmpty()) {
        error = text("RTTY TX safety directory must be an existing absolute directory.");
        return false;
    }
    m_statePath = QDir(canonical).filePath(QStringLiteral("rtty-tx-safety.state"));
    auto lockFile = std::make_unique<QLockFile>(
        QDir(canonical).filePath(QStringLiteral("rtty-tx-safety.lock")));
    lockFile->setStaleLockTime(0);
    if (!lockFile->tryLock(0)) {
        switch (lockFile->error()) {
        case QLockFile::LockFailedError:
            error = text("RTTY TX safety state is locked by another session.");
            break;
        case QLockFile::PermissionError:
            error = text("Permission denied while locking RTTY TX safety state.");
            break;
        default:
            error = text("Cannot lock RTTY TX safety state due to a file error.");
            break;
        }
        return false;
    }
    m_lock = std::move(lockFile);
    return true;
}

void RttyTxSafetyGuard::unlock()
{
    m_lock.reset();
}

bool RttyTxSafetyGuard::writeState(const QByteArray &state, QString &error)
{
    QSaveFile file(m_statePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        error = text("Cannot write RTTY TX safety state: %1").arg(file.errorString());
        return false;
    }
    if (file.write(state) != state.size()) {
        error = text("Cannot write RTTY TX safety state: %1").arg(file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        error = text("Cannot commit RTTY TX safety state: %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool RttyTxSafetyGuard::acknowledgePhysicalSafety(QString &error)
{
    if (!lock(error)) return false;
    const bool written = writeState(cleanState, error);
    unlock();
    return written;
}

bool RttyTxSafetyGuard::acquire(QString &error)
{
    if (!lock(error)) return false;
    QFile file(m_statePath);
    if (!file.open(QIODevice::ReadOnly)) {
        error = text("RTTY TX safety state is unavailable; physical recovery is required: %1")
                    .arg(file.errorString());
        unlock();
        return false;
    }
    const QByteArray state = file.read(64);
    if (file.error() != QFileDevice::NoError || state != cleanState || !file.atEnd()) {
        error = text("RTTY TX safety state is not clean; physical recovery is required.");
        unlock();
        return false;
    }
    file.close();
    if (!writeState(activeState, error)) {
        unlock();
        return false;
    }
    return true;
}

bool RttyTxSafetyGuard::finishClean(QString &error)
{
    error.clear();
    if (!m_lock) {
        error = text("RTTY TX safety guard is not held.");
        return false;
    }
    if (!writeState(cleanState, error)) return false;
    unlock();
    return true;
}

} // namespace logger
