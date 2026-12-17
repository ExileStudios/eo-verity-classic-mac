#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace verity::audio {

struct Clip {
    int rate = 0;
    std::vector<std::uint8_t> mono;
};

bool DecodeWave(std::span<const std::uint8_t> bytes, Clip& clip);

class Voice {
public:
    explicit Voice(std::shared_ptr<const Clip> clip) : clip_(std::move(clip)) {}

    void Play(bool looping);
    void Stop() { playing_ = false; }
    bool Playing() const { return playing_; }
    void SetVolume(long attenuation);
    void SetFrequency(long hertz);
    void MixInto(std::span<std::int16_t> out);

private:
    std::shared_ptr<const Clip> clip_;
    std::size_t frame_ = 0;
    std::uint32_t fraction_ = 0;
    std::uint32_t step_ = 0;
    int gain_ = 256;
    bool playing_ = false;
    bool looping_ = false;
};

class Source {
public:
    virtual ~Source() = default;
    virtual bool Active() const = 0;
    virtual void MixInto(std::span<std::int16_t> out, int gain) = 0;
};

class Mixer {
public:
    static constexpr int kOutputRate = 11127;

    static Mixer& Instance();

    void Add(const std::shared_ptr<Voice>& voice);
    void Remove(const std::shared_ptr<Voice>& voice);
    void SetMusic(std::shared_ptr<Source> music);
    void SetMusicVolume(long hundredths_of_db);
    bool Active() const;
    void StopEffects();
    void Render(std::span<std::uint8_t> out);

private:
    std::vector<std::shared_ptr<Voice>> voices_;
    std::shared_ptr<Source> music_;
    int music_gain_ = 256;
};

} // namespace verity::audio
