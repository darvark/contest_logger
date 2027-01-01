// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <mutex>

namespace logger {

inline std::mutex &portAudioMutex()
{
    static std::mutex mutex;
    return mutex;
}

} // namespace logger
