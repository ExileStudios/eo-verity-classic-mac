#include <classic/MidiSynth.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <limits>

namespace verity::classic {

namespace {

constexpr int kDrums = 9;
constexpr std::uint32_t kDefaultTempo = 500000;
constexpr std::uint32_t kMicroseconds = 1000000;
constexpr std::uint16_t kCenteredBend = 8192;
constexpr int kRate = audio::Mixer::kOutputRate;
constexpr int kDrumFrames = kRate / 16;

constexpr auto MakeSteps()
{
    constexpr double kSemitone = 1.0594630943592953;
    constexpr double kFirstNoteHz = 8.175798915643707; // MIDI key 0 (C-1)
    constexpr double kPhaseScale = 4294967296.0 / kRate;
    std::array<std::uint32_t, 128> steps{};
    double frequency = kFirstNoteHz;
    for (auto& step : steps) {
        // Keep the oscillator below Nyquist even for the highest keys.
        step = static_cast<std::uint32_t>(std::min(frequency, kRate / 2.0) * kPhaseScale);
        frequency *= kSemitone;
    }
    return steps;
}

std::uint32_t Step(int key, int bend)
{
    constexpr auto kSteps = MakeSteps();
    // General MIDI's default bend range is two semitones.
    const int pitch = std::clamp(key * 4096 + bend - kCenteredBend, 0, 127 * 4096);
    const auto left = kSteps[pitch / 4096];
    const auto right = kSteps[std::min(pitch / 4096 + 1, 127)];
    return left + ((right - left) >> 12) * static_cast<unsigned>(pitch % 4096);
}

std::uint16_t Big16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>((bytes[0] << 8) | bytes[1]);
}

std::uint32_t Big32(const std::uint8_t* bytes)
{
    return (static_cast<std::uint32_t>(Big16(bytes)) << 16) | Big16(bytes + 2);
}

} // namespace

bool MidiSynth::Track::Var(std::uint32_t& value)
{
    value = 0;
    for (int i = 0; i < 4 && !remaining.empty(); ++i) {
        const auto byte = remaining.front();
        remaining = remaining.subspan(1);
        value = (value << 7) | (byte & 127U);
        if (!(byte & 128U))
            return true;
    }
    return false;
}

void MidiSynth::Track::Next()
{
    std::uint32_t delta = 0;
    if (!Var(delta) || delta > std::numeric_limits<std::uint32_t>::max() - tick) {
        remaining = {};
        return;
    }
    tick += delta;
}

bool MidiSynth::Start(std::span<const std::uint8_t> midi, double from_seconds)
{
    Halt();
    if (midi.size() < 14 || std::memcmp(midi.data(), "MThd", 4))
        return false;
    const auto header = Big32(midi.data() + 4);
    const auto format = Big16(midi.data() + 8);
    const auto count = Big16(midi.data() + 10);
    division_ = Big16(midi.data() + 12);
    if (header < 6 || header > midi.size() - 8 || format > 1 || count == 0 || count > tracks_.size() ||
        division_ == 0 || division_ >= 0x8000)
        return false;

    midi = midi.subspan(8 + header);
    for (unsigned i = 0; i < count; ++i) {
        if (midi.size() < 8 || std::memcmp(midi.data(), "MTrk", 4) || Big32(midi.data() + 4) > midi.size() - 8) {
            Halt();
            return false;
        }
        const auto length = Big32(midi.data() + 4);
        tracks_[i].remaining = midi.subspan(8, length);
        tracks_[i].Next();
        midi = midi.subspan(8 + length);
    }
    Schedule();
    auto skip = from_seconds > 0.0 ? static_cast<std::uint64_t>(from_seconds * kRate) : 0U;
    while (next_ && skip >= frames_to_event_) {
        skip -= frames_to_event_;
        Dispatch();
        Schedule();
    }
    if (next_)
        frames_to_event_ -= skip;
    return Active();
}

void MidiSynth::Halt()
{
#if !defined(VERITY_MONO_SURFACES)
    ++generation_;
#endif
    tracks_ = {};
    channels_ = {};
    notes_ = {};
    next_ = nullptr;
    victim_ = 0;
    tick_ = 0;
    tempo_ = kDefaultTempo;
    tempo_remainder_ = 0;
    sample_remainder_ = 0;
    frames_to_event_ = 0;
    noise_ = 1;
}

void MidiSynth::Schedule()
{
    next_ = nullptr;
    for (auto& track : tracks_)
        if (!track.remaining.empty() && (!next_ || track.tick < next_->tick))
            next_ = &track;
    if (!next_) {
        notes_ = {};
        return;
    }

    const auto scaled = static_cast<std::uint64_t>(next_->tick - tick_) * tempo_ + tempo_remainder_;
    const auto micros = scaled / division_;
    tempo_remainder_ = static_cast<std::uint32_t>(scaled % division_);
    const auto tail = micros % kMicroseconds * kRate + sample_remainder_;
    frames_to_event_ = micros / kMicroseconds * kRate + tail / kMicroseconds;
    sample_remainder_ = static_cast<std::uint32_t>(tail % kMicroseconds);
    tick_ = next_->tick;
}

void MidiSynth::Dispatch()
{
    auto& track = *next_;
    auto& rest = track.remaining;
    auto status = rest.front();
    if (status & 128U)
        rest = rest.subspan(1);
    else
        status = track.running;
    if (status == 0xff || status == 0xf0 || status == 0xf7) {
        std::uint8_t meta = 0;
        if (status == 0xff && !rest.empty()) {
            meta = rest.front();
            rest = rest.subspan(1);
        }
        std::uint32_t length = 0;
        if (!track.Var(length) || length > rest.size() || meta == 0x2f) {
            rest = {};
            return;
        }
        if (meta == 0x51 && length == 3) {
            const auto tempo = (static_cast<std::uint32_t>(rest[0]) << 16) | Big16(rest.data() + 1);
            if (tempo)
                tempo_ = tempo;
        }
        rest = rest.subspan(length);
    } else {
        const int kind = status >> 4;
        const unsigned length = kind == 12 || kind == 13 ? 1 : 2;
        if (kind < 8 || kind > 14 || rest.size() < length || rest[0] >= 128 || (length == 2 && rest[1] >= 128)) {
            rest = {};
            return;
        }
        track.running = status;
        Message(status, rest[0], length == 2 ? rest[1] : 0);
        rest = rest.subspan(length);
    }
    track.Next();
}

void MidiSynth::Message(std::uint8_t status, std::uint8_t a, std::uint8_t b)
{
    const int index = status & 15;
    auto& channel = channels_[index];
    const auto kind = status >> 4;
    if (kind == 8 || kind == 9) {
        if (kind == 8 || b == 0) {
            for (auto& note : notes_)
                if (note.channel == index && note.key == a && index != kDrums) {
                    note.held = false;
                    if (!channel.sustain)
                        note.velocity = 0;
                }
            return;
        }
        auto free = std::find_if(notes_.begin(), notes_.end(), [](const Note& note) { return !note.velocity; });
        if (free == notes_.end()) {
            free = notes_.begin() + victim_;
            victim_ = (victim_ + 1) % notes_.size();
        }
        *free = {0,   Step(a, channel.bend), index == kDrums ? kDrumFrames : 0, static_cast<std::uint8_t>(index), a, b,
                 true};
    } else if (kind == 12) {
        channel.program = a;
    } else if (kind == 14) {
        channel.bend = static_cast<std::uint16_t>((b << 7) | a);
        for (auto& note : notes_)
            if (note.channel == index && note.velocity)
                note.step = Step(note.key, channel.bend);
    } else if (kind == 11) {
        if (a == 7)
            channel.volume = b;
        else if (a == 11)
            channel.expression = b;
        else if (a == 64) {
            channel.sustain = b >= 64;
            if (!channel.sustain)
                for (auto& note : notes_)
                    if (note.channel == index && !note.held && index != kDrums)
                        note.velocity = 0;
        } else if (a == 120 || a == 123) {
            for (auto& note : notes_)
                if (note.channel == index)
                    note.velocity = 0;
        }
    }
}

void MidiSynth::RenderNotes(std::span<std::int16_t> out, int gain)
{
    for (auto& note : notes_) {
        if (!note.velocity)
            continue;
        const auto& channel = channels_[note.channel];
        const int level = (note.velocity * channel.volume * channel.expression >> 16) * gain >> 8;
        if (note.channel == kDrums) {
            const auto count = std::min(out.size(), static_cast<std::size_t>(note.remaining));
            for (auto& sample : out.first(count)) {
                noise_ = static_cast<std::uint16_t>((noise_ >> 1) ^ ((noise_ & 1U) ? 0xb400U : 0U));
                sample += static_cast<std::int16_t>((noise_ & 1U) ? level : -level);
            }
            note.remaining -= static_cast<int>(count);
            if (!note.remaining)
                note.velocity = 0;
            continue;
        }
        auto phase = note.phase;
        if (channel.program < 24 || channel.program >= 80) {
            for (auto& sample : out) {
                const int ramp = static_cast<int>(phase >> 24);
                const auto triangle = static_cast<std::int16_t>((ramp < 128 ? ramp : 255 - ramp) * 2 - 127);
                sample += static_cast<std::int16_t>(triangle * level >> 7);
                phase += note.step;
            }
        } else {
            const auto duty = channel.program < 40 ? 0xc0000000U : 0x80000000U;
            for (auto& sample : out) {
                sample += static_cast<std::int16_t>(phase < duty ? level : -level);
                phase += note.step;
            }
        }
        note.phase = phase;
    }
}

void MidiSynth::RenderMono(std::span<std::int16_t> out, int gain)
{
    while (next_) {
        if (!frames_to_event_) {
            Dispatch();
            Schedule();
            continue;
        }
        if (out.empty())
            break;
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(frames_to_event_, out.size()));
        RenderNotes(out.first(count), gain);
        frames_to_event_ -= count;
        out = out.subspan(count);
    }
}

#if defined(VERITY_MONO_SURFACES)
void MidiSynth::MixInto(std::span<std::int16_t> out, int gain)
{
    RenderMono(out, gain);
}
#else
void MidiSynth::MixInto(std::span<float> out, [[maybe_unused]] int rate)
{
    // The phase table and MIDI clock use the mixer's fixed rate. Each note peaks at 31 before gain.
    assert(rate == kRate);
    std::array<std::int16_t, 256> scratch;
    while (next_ && out.size() >= 2) {
        const auto mono = std::span(scratch).first(std::min(out.size() / 2, scratch.size()));
        std::fill(mono.begin(), mono.end(), 0);
        RenderMono(mono, 256 * 64);
        for (const auto sample : mono) {
            const auto value = sample / 32768.0F;
            out[0] += value;
            out[1] += value;
            out = out.subspan(2);
        }
    }
}
#endif

} // namespace verity::classic
