#pragma once

#include <verity/audio/Music.h>

#include <array>

namespace verity::classic {

class MidiSynth final : public audio::Synthesizer {
public:
    bool Start(std::span<const std::uint8_t> midi, double from_seconds) override;
    void Halt() override;
    bool Active() const override { return next_ != nullptr; }
#if defined(VERITY_MONO_SURFACES)
    void MixInto(std::span<std::int16_t> out, int gain) override;
#else
    void MixInto(std::span<float> out, int rate) override;
    std::uint32_t Generation() const override { return generation_; }
#endif

private:
    struct Track {
        std::span<const std::uint8_t> remaining;
        std::uint32_t tick = 0;
        std::uint8_t running = 0;

        void Next();
        bool Var(std::uint32_t& value);
    };

    struct Channel {
        std::uint8_t program = 0;
        std::uint8_t volume = 100;
        std::uint8_t expression = 127;
        std::uint16_t bend = 8192;
        bool sustain = false;
    };

    struct Note {
        std::uint32_t phase = 0;
        std::uint32_t step = 0;
        int remaining = 0;
        std::uint8_t channel = 0;
        std::uint8_t key = 0;
        std::uint8_t velocity = 0;
        bool held = false;
    };

    void Schedule();
    void Dispatch();
    void Message(std::uint8_t status, std::uint8_t a, std::uint8_t b);
    void RenderNotes(std::span<std::int16_t> out, int gain);
    void RenderMono(std::span<std::int16_t> out, int gain);

    std::array<Track, 64> tracks_{};
    std::array<Channel, 16> channels_{};
#if defined(VERITY_MONO_SURFACES)
    std::array<Note, 4> notes_{};
#else
    std::array<Note, 16> notes_{};
    std::uint32_t generation_ = 0;
#endif
    Track* next_ = nullptr;
    std::size_t victim_ = 0;
    std::uint32_t division_ = 0;
    std::uint32_t tick_ = 0;
    std::uint32_t tempo_ = 500000;
    std::uint32_t tempo_remainder_ = 0;
    std::uint32_t sample_remainder_ = 0;
    std::uint64_t frames_to_event_ = 0;
    std::uint16_t noise_ = 1;
};

} // namespace verity::classic
