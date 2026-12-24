#pragma once

#include "sj_banter.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nax::sj {

struct ParsedVoiceWav {
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits_per_sample = 0;
    uint32_t duration_ms = 0;
    std::vector<int16_t> pcm16;
    // 50 Hz (20 ms per bucket) smoothed speech amplitude envelope [0..255] for real-time lip-sync.
    std::vector<uint8_t> lip_envelope_50hz;
    bool valid = false;
};

// Computes a deterministic 32-bit FNV-1a hash of trimmed lowercased banter text for stable voice clip filenames.
uint32_t hash_banter_line_text(std::string_view text) noexcept;

// Parses a 16-bit PCM RIFF/WAVE byte buffer and computes its 50 Hz lip-sync amplitude envelope.
ParsedVoiceWav parse_pcm16_wav_bytes(const uint8_t* data, size_t size);

// Resolves the highest-priority .wav clip under voices_dir for a chosen custom banter line, or empty string if none exists.
// When is_mood_variant is true, resolves emotion-qualified filenames (<Event>_<Emotion>_<hash|NN>.wav) and never falls back
// to unrelated unsuffixed base slot files (<Event>_<NN>.wav).
std::wstring resolve_banter_voice_wav_path(
    const std::wstring& voices_dir,
    BanterEvent ev,
    size_t line_index,
    std::string_view line_text,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse,
    bool is_mood_variant = false,
    const char* emotion_name = nullptr,
    const wchar_t* forced_voice_folder = nullptr);

// Lightweight System32 winmm waveOut voice player with lock-free seqlock POD lip-sync envelope sampling.
class SpouseVoicePlayer {
public:
    SpouseVoicePlayer();
    ~SpouseVoicePlayer();

    SpouseVoicePlayer(const SpouseVoicePlayer&) = delete;
    SpouseVoicePlayer& operator=(const SpouseVoicePlayer&) = delete;

    // Loads and plays a PCM16 .wav file asynchronously at volume_pct [0..100]. Stops any previously playing clip first.
    bool play_wav_file(
        const std::wstring& wav_path,
        uint32_t volume_pct,
        uint64_t now_ms,
        uint32_t& out_duration_ms);

    // Stops any active playback cleanly and resets lip-sync state.
    void stop() noexcept;

    bool is_playing(uint64_t now_ms) const noexcept;

    // Lock-free and allocation-free (safe on IPoseModifier animation thread): samples smooth mouth opening [0..1] and lip rounding [0..1].
    bool sample_lip_sync(uint64_t now_ms, float& out_mouth_open, float& out_lip_round) const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace nax::sj
