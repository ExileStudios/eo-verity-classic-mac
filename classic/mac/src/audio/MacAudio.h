#pragma once

#include <Sound.h>

#include <array>
#include <cstdint>
#include <memory>

namespace verity::classic {

class MacAudio {
public:
    MacAudio() = default;
    ~MacAudio();
    MacAudio(const MacAudio&) = delete;
    MacAudio& operator=(const MacAudio&) = delete;

    void Pump();
    short TakeError();

private:
    void Fail(short error);

    template <std::size_t Frames> struct Packet {
#if defined(VERITY_MONO_SURFACES)
        SoundHeader header{};
        std::array<std::uint8_t, Frames> samples{};
#else
        ExtSoundHeader header{};
        std::array<std::int16_t, Frames * 2> samples{};
#endif
        volatile bool busy = false;
    };

    template <std::size_t Frames> short Submit(SndChannelPtr& channel, Packet<Frames>& packet);
#if defined(VERITY_MONO_SURFACES)
    std::array<Packet<1024>, 3> queue_{};
#else
    void PumpMusic();
    SndChannelPtr music_channel_ = nullptr;
    using MusicQueue = std::array<Packet<8192>, 32>;
    std::unique_ptr<MusicQueue> music_queue_;
    std::size_t next_music_ = 0;
    std::uint32_t generation_ = 0;
    std::array<Packet<2048>, 3> queue_{};
#endif
    SndChannelPtr channel_ = nullptr;
    SndCallbackUPP callback_ = nullptr;
    short error_ = 0;
    bool failed_ = false;
};

} // namespace verity::classic
