#include "MacAudio.h"

#include <verity/audio/Music.h>

#include <cstddef>
#include <new>
#include <utility>

namespace verity::classic {

namespace {

// The Sound Manager calls this at interrupt time. It touches only the nonrelocatable packet flag in the command.
pascal void Finished(SndChannelPtr, SndCommand* command)
{
    *reinterpret_cast<volatile bool*>(command->param2) = false;
}

#if defined(VERITY_MONO_SURFACES)
constexpr long kChannelFormat = 0x80; // initMono
constexpr Fixed kRate11kHz = 0x2b7745d1;
#else
constexpr long kChannelFormat = 0xc0; // initStereo
static_assert(audio::Mixer::kOutputRate == 44100 && audio::Mixer::kOutputChannels == 2);
static_assert(offsetof(ExtSoundHeader, numFrames) == 22 && offsetof(ExtSoundHeader, sampleSize) == 48);
#endif
constexpr unsigned char kMiddleC = 60;

} // namespace

MacAudio::~MacAudio()
{
#if !defined(VERITY_MONO_SURFACES)
    if (music_channel_)
        SndDisposeChannel(music_channel_, true);
#endif
    if (channel_)
        SndDisposeChannel(channel_, true);
    if (callback_)
        DisposeSndCallbackUPP(callback_);
}

void MacAudio::Fail(short error)
{
    error_ = error;
    failed_ = true;
    if (channel_) {
        SndDisposeChannel(channel_, true);
        channel_ = nullptr;
    }
#if !defined(VERITY_MONO_SURFACES)
    if (music_channel_) {
        SndDisposeChannel(music_channel_, true);
        music_channel_ = nullptr;
    }
#endif
    audio::Music::Instance().AttachSynthesizer(nullptr);
}

short MacAudio::TakeError()
{
    return std::exchange(error_, 0);
}

template <std::size_t Frames> short MacAudio::Submit(SndChannelPtr& channel, Packet<Frames>& packet)
{
    if (!callback_) {
        callback_ = NewSndCallbackUPP(Finished);
        if (!callback_)
            return memFullErr;
    }
    if (!channel) {
        if (const auto error = SndNewChannel(&channel, sampledSynth, kChannelFormat, callback_)) {
            channel = nullptr;
            return error;
        }
    }
    packet.header.samplePtr = reinterpret_cast<Ptr>(packet.samples.data());
#if defined(VERITY_MONO_SURFACES)
    packet.header.length = Frames;
    packet.header.sampleRate = kRate11kHz;
    packet.header.encode = stdSH;
#else
    packet.header.numChannels = audio::Mixer::kOutputChannels;
    packet.header.numFrames = Frames;
    packet.header.sampleSize = 16;
    packet.header.sampleRate = static_cast<Fixed>(44100UL << 16);
    packet.header.AIFFSampleRate = {0x400e, 0xac44000000000000ULL}; // 44100 as an extended80
    packet.header.encode = extSH;
#endif
    packet.header.baseFrequency = kMiddleC;

    packet.busy = true;
    SndCommand play{bufferCmd, 0, reinterpret_cast<long>(&packet.header)};
    SndCommand release{callBackCmd, 0, reinterpret_cast<long>(&packet.busy)};
    const auto error = SndDoCommand(channel, &play, true);
    return error ? error : SndDoCommand(channel, &release, true);
}

#if !defined(VERITY_MONO_SURFACES)
void MacAudio::PumpMusic()
{
    auto& mixer = audio::Mixer::Instance();
    const auto generation = mixer.MusicGeneration();
    if (generation != generation_) {
        // A stop or a new segment invalidates queued sound. Natural end must let the final buffers drain.
        if (music_channel_) {
            SndDisposeChannel(music_channel_, true);
            music_channel_ = nullptr;
            for (auto& packet : *music_queue_)
                packet.busy = false;
        }
        generation_ = generation;
        next_music_ = 0;
    }
    if (!mixer.Active(audio::Mixer::Bus::Music))
        return;
    if (!music_queue_) {
        music_queue_.reset(new (std::nothrow) MusicQueue);
        if (!music_queue_) {
            Fail(memFullErr);
            return;
        }
    }
    // Build nearly six seconds of headroom incrementally, without adding that latency to a click or effect.
    auto& packet = (*music_queue_)[next_music_];
    if (packet.busy)
        return;
    mixer.Render(packet.samples, audio::Mixer::Bus::Music);
    if (const auto error = Submit(music_channel_, packet)) {
        Fail(error);
        return;
    }
    next_music_ = (next_music_ + 1) % music_queue_->size();
}
#endif

void MacAudio::Pump()
{
    auto& mixer = audio::Mixer::Instance();
    if (failed_) {
        mixer.StopEffects();
        return;
    }
    for (auto& packet : queue_) {
        if (packet.busy)
            continue;
#if defined(VERITY_MONO_SURFACES)
        if (!mixer.Active())
            break;
        mixer.Render(packet.samples);
#else
        if (!mixer.Active(audio::Mixer::Bus::Effects))
            break;
        mixer.Render(packet.samples, audio::Mixer::Bus::Effects);
#endif
        if (const auto error = Submit(channel_, packet)) {
            Fail(error);
            return;
        }
    }
#if !defined(VERITY_MONO_SURFACES)
    PumpMusic();
#endif
}

} // namespace verity::classic
