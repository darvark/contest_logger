// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_audio_input.h"
#include "core/ring_buffer.h"

#include <atomic>
#include <cstddef>

namespace logger {

// Single producer and single consumer; clear() requires both to be stopped.
class RttyAudioBuffer {
public:
    explicit RttyAudioBuffer(std::size_t capacity) : m_ring(capacity) {}

    void clear()
    {
        m_ring.clear();
        m_dropped.store(0);
        m_generation.store(0);
        m_ackGeneration.store(0);
        m_seenGeneration = 0;
    }

    void discontinuity() { m_generation.fetch_add(1, std::memory_order_release); }
    void discard(std::size_t samples) { m_dropped.fetch_add(samples, std::memory_order_relaxed); }

    std::size_t push(const float *samples, std::size_t count)
    {
        if (m_generation.load(std::memory_order_relaxed)
            != m_ackGeneration.load(std::memory_order_acquire)) {
            discard(count);
            return 0;
        }
        const auto written = m_ring.push(samples, count);
        if (written != count) {
            discard(count - written);
            discontinuity();
        }
        return written;
    }

    RttyAudioReadResult read(float *samples, std::size_t capacity)
    {
        RttyAudioReadResult result;
        const auto generation = m_generation.load(std::memory_order_acquire);
        if (generation != m_seenGeneration) {
            result.discontinuities = generation - m_seenGeneration;
            result.droppedSamples = m_ring.size();
            m_ring.clear();
            m_seenGeneration = generation;
            m_ackGeneration.store(generation, std::memory_order_release);
        }
        result.droppedSamples += m_dropped.exchange(0);
        result.samples = m_ring.pop(samples, capacity);
        return result;
    }

private:
    gtty::SpscRing<float> m_ring;
    std::atomic<std::size_t> m_dropped{0};
    // Publishing pauses after a gap until queued samples have been discarded.
    std::atomic<std::size_t> m_generation{0};
    std::atomic<std::size_t> m_ackGeneration{0};
    std::size_t m_seenGeneration = 0;
};

} // namespace logger
