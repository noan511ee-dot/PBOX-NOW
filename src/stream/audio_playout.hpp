// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "audio_format.hpp"

namespace opennow::audio
{
class PlayoutQueue
{
  public:
    static constexpr unsigned capacity = 5760, grain = 256;
    static constexpr unsigned baseTarget = 960, recoverAfterPops = 600;
    bool open(unsigned channels) noexcept
    {
        outputChannels_ = channels == 8 ? 8 : 2;
        read_ = used_ = peak_ = dropped_ = underruns_ = 0;
        lastFrame_.fill(0);
        target_ = baseTarget;
        packetFrames_ = 0;
        primed_ = false;
        stablePops_ = 0;
        return channels == 2 || channels == 8;
    }
    void clear() noexcept
    {
        read_ = used_ = packetFrames_ = 0;
        lastFrame_.fill(0);
        primed_ = false;
    }
    void push(const std::int16_t *pcm, unsigned frames, unsigned channels) noexcept
    {
        if (!pcm || !frames || frames > capacity ||
            (channels != 2 && channels != 6 && channels != 8) || channels > outputChannels_)
            return;
        packetFrames_ = frames;
        const unsigned limit = std::min(capacity, std::max(target_ * 2, frames));
        if (used_ + frames > limit)
        {
            const unsigned excess = used_ + frames - limit;
            read_ = (read_ + excess) % capacity;
            used_ -= excess;
            dropped_ += excess;
        }
        unsigned at = (read_ + used_) % capacity;
        for (unsigned i = 0; i < frames; ++i)
        {
            outputFrame(pcm + i * channels, channels, pcm_.data() + at * outputChannels_,
                        outputChannels_);
            if (++at == capacity)
                at = 0;
        }
        used_ += frames;
        peak_ = std::max(peak_, used_);
    }
    void pop(std::int16_t *block) noexcept
    {
        std::fill_n(block, grain * outputChannels_, 0);
        if (!primed_ && used_ >= std::min(std::min(capacity, std::max(target_ * 2, packetFrames_)),
                                          target_ + packetFrames_))
            primed_ = true;
        if (!primed_)
        {
            lastFrame_.fill(0);
            return;
        }
        const unsigned count = std::min(used_, grain);
        const unsigned first = std::min(count, capacity - read_);
        std::copy_n(pcm_.data() + read_ * outputChannels_, first * outputChannels_, block);
        std::copy_n(pcm_.data(), (count - first) * outputChannels_, block + first * outputChannels_);
        read_ = (read_ + count) % capacity;
        used_ -= count;
        if (count < grain)
        {
            const unsigned fade = std::min(32u, grain - count);
            for (unsigned i = 0; i < fade; ++i)
                for (unsigned channel = 0; channel < outputChannels_; ++channel)
                {
                    const std::int16_t start = count ? block[(count - 1) * outputChannels_ + channel]
                                                     : lastFrame_[channel];
                    block[(count + i) * outputChannels_ + channel] = static_cast<std::int16_t>(
                        static_cast<std::int32_t>(start) * static_cast<std::int32_t>(fade - i - 1) /
                        static_cast<std::int32_t>(fade));
                }
            primed_ = false;
            ++underruns_;
            target_ = std::min(1920u, target_ + 480);
            stablePops_ = 0;
        }
        else if (target_ > baseTarget && ++stablePops_ >= recoverAfterPops)
        {
            // The stream has gone a few seconds without an underrun: claw back one step of
            // the latency this target grew by, so a past network blip doesn't keep adding
            // delay for the rest of the session once things have actually recovered.
            target_ = std::max(baseTarget, target_ - 160);
            stablePops_ = 0;
        }
        if (count == grain)
            std::copy_n(block + (grain - 1) * outputChannels_, outputChannels_, lastFrame_.data());
        else
            lastFrame_.fill(0);
    }
    unsigned frames() const noexcept
    {
        return used_;
    }
    unsigned peak() const noexcept
    {
        return peak_;
    }
    unsigned dropped() const noexcept
    {
        return dropped_;
    }
    unsigned underruns() const noexcept
    {
        return underruns_;
    }
    unsigned target() const noexcept
    {
        return target_;
    }

  private:
    std::array<std::int16_t, capacity * 8> pcm_{};
    std::array<std::int16_t, 8> lastFrame_{};
    unsigned outputChannels_ = 2, read_ = 0, used_ = 0, peak_ = 0, dropped_ = 0, underruns_ = 0,
             target_ = 960, packetFrames_ = 0, stablePops_ = 0;
    bool primed_ = false;
};
} // namespace opennow::audio
