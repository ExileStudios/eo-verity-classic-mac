#include <classic/MidiSynth.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {

void Wave()
{
#if defined(VERITY_MONO_SURFACES)
    constexpr std::uint8_t wav[] = {
        'R',  'I',  'F', 'F', 40,   0,    0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0,   1,   0,
        0x77, 0x2b, 0,   0,   0x77, 0x2b, 0, 0, 1,   0,   8,   0,   'd', 'a', 't', 'a', 4,  0, 0, 0, 0, 128, 255, 128,
    };
    auto clip = std::make_shared<verity::audio::Clip>();
    assert(!verity::audio::DecodeWave(std::span(wav).first(sizeof wav - 1), *clip));
    assert(verity::audio::DecodeWave(wav, *clip));

    auto voice = std::make_shared<verity::audio::Voice>(clip);
    verity::audio::Mixer mixer;
    mixer.Add(voice);
    voice->Play(false);
    std::array<std::uint8_t, 6> out{};
    mixer.Render(out);
    assert((out == std::array<std::uint8_t, 6>{0, 128, 255, 128, 128, 128}));
    assert(!voice->Playing());

    voice->SetFrequency(2 * verity::audio::Mixer::kOutputRate);
    voice->Play(true);
    mixer.Render(out);
    assert((out == std::array<std::uint8_t, 6>{0, 255, 0, 255, 0, 255}));
    voice->SetVolume(-10000);
    mixer.Render(out);
    assert(std::all_of(out.begin(), out.end(), [](auto sample) { return sample == 128; }));
    mixer.StopEffects();
    assert(!mixer.Active());
#else
    constexpr std::uint8_t wav[] = {
        'R', 'I', 'F', 'F', 44, 0, 0,    0,    'W', 'A',  'V',  'E',  'f', 'm',  't',  ' ',  16, 0,
        0,   0,   1,   0,   2,  0, 0x44, 0xac, 0,   0,    0x10, 0xb1, 2,   0,    4,    0,    16, 0,
        'd', 'a', 't', 'a', 8,  0, 0,    0,    0,   0x40, 0,    0xc0, 0,   0x80, 0xff, 0x7f,
    };
    auto clip = std::make_shared<verity::audio::Clip>();
    assert(verity::audio::DecodeWave(wav, *clip));
    auto voice = std::make_shared<verity::audio::Voice>(clip);
    verity::audio::Mixer mixer;
    mixer.Add(voice);
    voice->Play(false);
    assert(mixer.Active());
    std::array<std::int16_t, 6> out{};
    mixer.Render(out);
    assert((out == std::array<std::int16_t, 6>{16384, -16384, -32768, 32767, 0, 0}));
    assert(!mixer.Active());
    voice->Play(true);
    mixer.StopEffects();
    assert(!voice->Playing());
#endif
}

void Midi()
{
    // A tempo change after one beat and a running-status note off after two beats.
    constexpr std::uint8_t midi[] = {
        'M', 'T', 'h', 'd', 0,  0,    0,    6,  0,    1,    0,    2,  0,    96,   'M',  'T',  'r', 'k',
        0,   0,   0,   11,  96, 0xff, 0x51, 3,  0x0f, 0x42, 0x40, 96, 0xff, 0x2f, 0,    'M',  'T', 'r',
        'k', 0,   0,   0,   12, 0,    0x90, 60, 127,  0x81, 0x40, 60, 0,    0,    0xff, 0x2f, 0,
    };
    verity::classic::MidiSynth music;
    assert(!music.Start(std::span(midi).first(sizeof midi - 1), 0.0));
    assert(music.Start(midi, 0.0));
    const int frames = 3 * verity::audio::Mixer::kOutputRate / 2;
#if defined(VERITY_MONO_SURFACES)
    std::vector<std::int16_t> out(static_cast<std::size_t>(frames) + 32, 0);
    music.MixInto(out, 256);
    assert(!music.Active());
    assert(std::any_of(out.begin(), out.begin() + 256, [](auto sample) { return sample != 0; }));
    assert(std::any_of(out.begin() + frames - 256, out.begin() + frames, [](auto sample) { return sample != 0; }));
    assert(std::all_of(out.begin() + frames, out.end(), [](auto sample) { return sample == 0; }));

    assert(music.Start(midi, 1.0));
    std::fill(out.begin(), out.end(), 0);
    music.MixInto(std::span(out).first(256), 256);
    assert(std::any_of(out.begin(), out.begin() + 256, [](auto sample) { return sample != 0; }));
    music.Halt();
    assert(!music.Active());
#else
    auto& player = verity::audio::Music::Instance();
    auto& mixer = verity::audio::Mixer::Instance();
    player.AttachSynthesizer(std::make_shared<verity::classic::MidiSynth>());
    assert(player.Play(midi));
    assert(mixer.Active());
    using Bus = verity::audio::Mixer::Bus;
    const auto first_track = mixer.MusicGeneration();
    assert(mixer.Active(Bus::Music) && !mixer.Active(Bus::Effects));
    std::array<std::int16_t, 512> effects{};
    mixer.Render(effects, Bus::Effects);
    assert(std::all_of(effects.begin(), effects.end(), [](auto v) { return v == 0; }));
    auto clip = std::make_shared<verity::audio::Clip>();
    clip->channels = 2;
    clip->rate = verity::audio::Mixer::kOutputRate;
    clip->samples = {16384, -16384};
    auto voice = std::make_shared<verity::audio::Voice>(clip);
    mixer.Add(voice);
    voice->Play(false);
    std::vector<std::int16_t> out(2 * (frames + 32));
    mixer.Render(out, Bus::Music);
    assert(std::any_of(out.begin(), out.begin() + 512, [](auto v) { return v != 0; }));
    assert(std::any_of(out.begin() + 2 * frames - 512, out.end(), [](auto v) { return v != 0; }));
    assert(std::all_of(out.begin() + 2 * frames, out.end(), [](auto v) { return v == 0; }));
    for (std::size_t i = 0; i < out.size(); i += 2)
        assert(out[i] == out[i + 1]);
    assert(!mixer.Active(Bus::Music) && mixer.Active(Bus::Effects));
    assert(mixer.MusicGeneration() == first_track);
    mixer.Render(effects, Bus::Effects);
    assert(effects[0] == 16384 && effects[1] == -16384);
    mixer.Remove(voice);
    assert(player.Play(midi));
    const auto restarted = mixer.MusicGeneration();
    assert(restarted != first_track);
    player.Stop();
    assert(mixer.MusicGeneration() != restarted);
    assert(!mixer.Active());
    player.AttachSynthesizer(nullptr);
#endif
}

bool CheckFiles(const std::filesystem::path& base)
{
    int effects = 0;
    int songs = 0;
    for (const auto* folder : {"sfx", "mfx", "jbox"}) {
        for (const auto& file : std::filesystem::directory_iterator(base / folder)) {
            const auto extension = file.path().extension();
            if (extension != ".wav" && extension != ".mid")
                continue;
            std::ifstream stream(file.path(), std::ios::binary);
            const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)), {});
            bool okay;
            if (extension == ".wav") {
                verity::audio::Clip clip;
                okay = verity::audio::DecodeWave(bytes, clip);
                ++effects;
            } else {
                verity::classic::MidiSynth music;
                const auto midi = verity::audio::StandardMidiFile(bytes);
                okay = verity::audio::MidiDurationSeconds(midi) >= 0 && music.Start(midi, 0.0);
                ++songs;
            }
            if (!okay) {
                std::cerr << "Could not read " << file.path() << '\n';
                return false;
            }
        }
    }
    std::cout << "Read " << effects << " WAVs and " << songs << " MIDI tracks\n";
    return effects > 0 && songs > 0;
}

} // namespace

int main(int argc, char** argv)
{
    Wave();
    Midi();
    return argc == 1 || CheckFiles(argv[1]) ? 0 : 1;
}
