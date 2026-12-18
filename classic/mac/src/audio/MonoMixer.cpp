#include <classic/MonoMixer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace verity::audio {

namespace {

constexpr int kUnity = 256;
constexpr int kSilence = 128;
constexpr int kPhaseBits = 16;
constexpr std::uint32_t kPhaseUnit = 1U << kPhaseBits;

std::uint16_t Little16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
}

std::uint32_t Little32(const std::uint8_t* bytes)
{
    return Little16(bytes) | (static_cast<std::uint32_t>(Little16(bytes + 2)) << 16);
}

int Gain(long attenuation)
{
    return attenuation == 0 ? kUnity : static_cast<int>(kUnity * std::pow(10.0, attenuation / 2000.0) + 0.5);
}

} // namespace

bool DecodeWave(std::span<const std::uint8_t> bytes, Clip& clip)
{
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) || std::memcmp(bytes.data() + 8, "WAVE", 4))
        return false;
    const std::uint8_t* format = nullptr;
    std::span<const std::uint8_t> pcm;
    for (std::size_t pos = 12; bytes.size() - pos >= 8;) {
        const auto* chunk = bytes.data() + pos;
        const std::uint32_t size = Little32(chunk + 4);
        pos += 8;
        if (size > bytes.size() - pos)
            return false;
        if (!std::memcmp(chunk, "fmt ", 4) && size >= 16)
            format = bytes.data() + pos;
        else if (!std::memcmp(chunk, "data", 4))
            pcm = bytes.subspan(pos, size);
        pos += size;
        if ((size & 1U) && pos < bytes.size())
            ++pos;
    }

    if (!format || Little16(format) != 1)
        return false;
    const auto channels = Little16(format + 2);
    const auto rate = Little32(format + 4);
    const auto bits = Little16(format + 14);
    if (channels < 1 || channels > 2 || rate == 0 || rate > 192000 || (bits != 8 && bits != 16))
        return false;
    const unsigned stride = channels * (bits / 8);
    if (pcm.empty() || pcm.size() % stride != 0)
        return false;

    clip.rate = static_cast<int>(rate);
    clip.mono.resize(pcm.size() / stride);
    for (auto& sample : clip.mono) {
        const auto* frame = pcm.data();
        if (bits == 8) {
            sample = channels == 1 ? frame[0] : static_cast<std::uint8_t>((frame[0] + frame[1]) / 2);
        } else {
            const int left = static_cast<std::int16_t>(Little16(frame));
            const int mono = channels == 1 ? left : (left + static_cast<std::int16_t>(Little16(frame + 2))) / 2;
            sample = static_cast<std::uint8_t>((mono + 32768) >> 8);
        }
        pcm = pcm.subspan(stride);
    }
    return true;
}

void Voice::Play(bool looping)
{
    if (!playing_ && frame_ >= clip_->mono.size()) {
        frame_ = 0;
        fraction_ = 0;
    }
    if (!step_)
        SetFrequency(0);
    playing_ = !clip_->mono.empty();
    looping_ = looping;
}

void Voice::SetVolume(long attenuation)
{
    gain_ = attenuation <= -10000 ? 0 : Gain(std::min(attenuation, 0L));
}

void Voice::SetFrequency(long hertz)
{
    const auto rate = hertz > 0 ? std::min(hertz, 200000L) : clip_->rate;
    step_ = static_cast<std::uint32_t>((static_cast<std::uint64_t>(rate) << kPhaseBits) / Mixer::kOutputRate);
}

void Voice::MixInto(std::span<std::int16_t> out)
{
    if (!playing_)
        return;
    const auto frames = clip_->mono.size();
    auto frame = frame_;
    auto fraction = fraction_;
    for (auto& mixed : out) {
        const auto sample = static_cast<std::int16_t>(clip_->mono[frame] - kSilence);
        mixed += static_cast<std::int16_t>((sample * gain_) >> 8);
        fraction += step_;
        frame += fraction >> kPhaseBits;
        fraction &= kPhaseUnit - 1;
        if (frame >= frames) {
            if (!looping_) {
                playing_ = false;
                break;
            }
            frame %= frames;
        }
    }
    frame_ = frame;
    fraction_ = fraction;
}

Mixer& Mixer::Instance()
{
    static Mixer mixer;
    return mixer;
}

void Mixer::Add(const std::shared_ptr<Voice>& voice)
{
    voices_.push_back(voice);
}

void Mixer::Remove(const std::shared_ptr<Voice>& voice)
{
    std::erase(voices_, voice);
}

void Mixer::SetMusic(std::shared_ptr<Source> music)
{
    music_ = std::move(music);
}

void Mixer::SetMusicVolume(long attenuation)
{
    music_gain_ = Gain(std::clamp(attenuation, -20000L, 2000L));
}

bool Mixer::Active() const
{
    return (music_ && music_->Active()) || std::any_of(voices_.begin(), voices_.end(), [](const auto& voice) {
        return voice->Playing();
    });
}

void Mixer::StopEffects()
{
    for (const auto& voice : voices_)
        voice->Stop();
}

void Mixer::Render(std::span<std::uint8_t> out)
{
    std::array<std::int16_t, 256> scratch;
    while (!out.empty()) {
        const auto count = std::min(out.size(), scratch.size());
        const auto mix = std::span(scratch).first(count);
        std::fill(mix.begin(), mix.end(), 0);
        for (const auto& voice : voices_)
            voice->MixInto(mix);
        if (music_ && music_->Active())
            music_->MixInto(mix, music_gain_);
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<std::uint8_t>(std::clamp(static_cast<int>(mix[i]) + kSilence, 0, 255));
        out = out.subspan(count);
    }
}

} // namespace verity::audio
