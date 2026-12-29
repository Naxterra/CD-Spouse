#include "sj_voice_player.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace nax::sj {

namespace {

uint16_t read_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t read_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

std::wstring widen_ascii_safe(std::string_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_' || c == '-') {
            out.push_back(static_cast<wchar_t>(u));
        } else if (c == ' ') {
            out.push_back(L'_');
        }
    }
    return out;
}

bool file_exists_non_dir(const std::wstring& path) noexcept {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u;
}

std::wstring format_slot_name(const char* event_key, size_t line_index, const char* emotion_name = nullptr) {
    wchar_t buf[128]{};
    const std::wstring ev_w = widen_ascii_safe(event_key ? event_key : "Unknown");
    if (emotion_name && emotion_name[0] != '\0') {
        const std::wstring emo_w = widen_ascii_safe(emotion_name);
        swprintf_s(buf, L"%ls_%ls_%02zu.wav", ev_w.c_str(), emo_w.c_str(), line_index + 1u);
    } else {
        swprintf_s(buf, L"%ls_%02zu.wav", ev_w.c_str(), line_index + 1u);
    }
    return std::wstring(buf);
}

std::wstring format_hash_name(const char* event_key, uint32_t text_hash, const char* emotion_name = nullptr) {
    wchar_t buf[128]{};
    const std::wstring ev_w = widen_ascii_safe(event_key ? event_key : "Unknown");
    if (emotion_name && emotion_name[0] != '\0') {
        const std::wstring emo_w = widen_ascii_safe(emotion_name);
        swprintf_s(buf, L"%ls_%ls_%08X.wav", ev_w.c_str(), emo_w.c_str(), text_hash);
    } else {
        swprintf_s(buf, L"%ls_%08X.wav", ev_w.c_str(), text_hash);
    }
    return std::wstring(buf);
}

} // namespace

uint32_t hash_banter_line_text(std::string_view text) noexcept {
    size_t b = 0;
    while (b < text.size() && std::isspace(static_cast<unsigned char>(text[b]))) {
        ++b;
    }
    size_t e = text.size();
    while (e > b && std::isspace(static_cast<unsigned char>(text[e - 1]))) {
        --e;
    }
    uint32_t h = 2166136261u;
    for (size_t i = b; i < e; ++i) {
        const unsigned char c = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(text[i])));
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

ParsedVoiceWav parse_pcm16_wav_bytes(const uint8_t* data, size_t size) {
    ParsedVoiceWav out{};
    if (!data || size < 44u) {
        return out;
    }
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        return out;
    }

    uint16_t audio_fmt = 0;
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits_per_sample = 0;
    const uint8_t* pcm_ptr = nullptr;
    uint32_t pcm_bytes = 0;

    size_t pos = 12u;
    while (pos + 8u <= size) {
        const uint8_t* hdr = data + pos;
        const uint32_t chunk_sz = read_u32_le(hdr + 4);
        const size_t body_off = pos + 8u;
        if (body_off > size || chunk_sz > (size - body_off)) {
            break;
        }
        if (std::memcmp(hdr, "fmt ", 4) == 0 && chunk_sz >= 16u) {
            audio_fmt = read_u16_le(data + body_off + 0);
            channels = read_u16_le(data + body_off + 2);
            sample_rate = read_u32_le(data + body_off + 4);
            bits_per_sample = read_u16_le(data + body_off + 14);
        } else if (std::memcmp(hdr, "data", 4) == 0 && chunk_sz > 0u) {
            pcm_ptr = data + body_off;
            pcm_bytes = chunk_sz;
        }
        pos = body_off + chunk_sz + (chunk_sz & 1u);
    }

    if (audio_fmt != 1u || (channels != 1u && channels != 2u) ||
        sample_rate < 8000u || sample_rate > 96000u || bits_per_sample != 16u ||
        !pcm_ptr || pcm_bytes < static_cast<uint32_t>(channels * 2u)) {
        return out;
    }

    // Cap single voice clip at 45 seconds (~8.6 MB stereo 48kHz) so malformed files cannot exhaust memory.
    const uint32_t bytes_per_frame = static_cast<uint32_t>(channels) * 2u;
    const uint32_t max_frames = sample_rate * 45u;
    const uint32_t frame_count = std::min<uint32_t>(pcm_bytes / bytes_per_frame, max_frames);
    if (frame_count == 0u) {
        return out;
    }

    const size_t sample_count = static_cast<size_t>(frame_count) * static_cast<size_t>(channels);
    out.pcm16.resize(sample_count);
    std::memcpy(out.pcm16.data(), pcm_ptr, sample_count * sizeof(int16_t));
    out.channels = channels;
    out.sample_rate = sample_rate;
    out.bits_per_sample = bits_per_sample;
    out.duration_ms = static_cast<uint32_t>((static_cast<uint64_t>(frame_count) * 1000ull) / sample_rate);

    // Compute 50 Hz (20 ms bucket) normalized RMS speech envelope for smooth jaw/lip animation.
    const uint32_t frames_per_bucket = std::max<uint32_t>(1u, sample_rate / 50u);
    const size_t bucket_count = (frame_count + frames_per_bucket - 1u) / frames_per_bucket;
    std::vector<float> raw_rms(bucket_count, 0.0f);
    float peak_rms = 0.0f;
    for (size_t b = 0; b < bucket_count; ++b) {
        const uint32_t f0 = static_cast<uint32_t>(b * frames_per_bucket);
        const uint32_t f1 = std::min<uint32_t>(frame_count, f0 + frames_per_bucket);
        double sum_sq = 0.0;
        for (uint32_t f = f0; f < f1; ++f) {
            float mono = static_cast<float>(out.pcm16[static_cast<size_t>(f) * channels]) / 32768.0f;
            if (channels == 2u) {
                mono = 0.5f * (mono + static_cast<float>(out.pcm16[static_cast<size_t>(f) * 2u + 1u]) / 32768.0f);
            }
            sum_sq += static_cast<double>(mono) * static_cast<double>(mono);
        }
        const float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(std::max<uint32_t>(1u, f1 - f0))));
        raw_rms[b] = rms;
        if (rms > peak_rms) {
            peak_rms = rms;
        }
    }

    const float norm_scale = (peak_rms > 0.015f) ? (1.0f / std::max(0.08f, peak_rms * 0.85f)) : 0.0f;
    out.lip_envelope_50hz.resize(bucket_count, 0u);
    float smoothed = 0.0f;
    for (size_t b = 0; b < bucket_count; ++b) {
        float lvl = std::clamp((raw_rms[b] - 0.008f) * norm_scale, 0.0f, 1.0f);
        // Slightly compress dynamics so gentle syllables still animate naturally.
        lvl = std::pow(lvl, 0.72f);
        // Fast attack, slightly softer decay for natural jaw motion.
        const float alpha = (lvl > smoothed) ? 0.72f : 0.42f;
        smoothed = smoothed + alpha * (lvl - smoothed);
        out.lip_envelope_50hz[b] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(smoothed * 255.0f)), 0, 255));
    }

    out.valid = true;
    return out;
}

std::wstring resolve_banter_voice_wav_path(
    const std::wstring& voices_dir,
    BanterEvent ev,
    size_t line_index,
    std::string_view line_text,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse,
    bool is_mood_variant,
    const char* emotion_name,
    const wchar_t* forced_voice_folder) {
    if (voices_dir.empty()) {
        return {};
    }
    const char* ev_key = banter_event_key(ev);
    const uint32_t txt_hash = hash_banter_line_text(line_text);
    const std::wstring hash_file = format_hash_name(ev_key, txt_hash);
    const std::wstring emo_hash_file = (is_mood_variant && emotion_name && emotion_name[0] != '\0')
        ? format_hash_name(ev_key, txt_hash, emotion_name)
        : std::wstring{};
    const std::wstring slot_file = is_mood_variant
        ? ((emotion_name && emotion_name[0] != '\0') ? format_slot_name(ev_key, line_index, emotion_name) : std::wstring{})
        : format_slot_name(ev_key, line_index);

    std::vector<std::wstring> folders;
    folders.reserve(8);
    auto push_unique_folder = [&](const std::wstring& f) {
        if (!f.empty() && std::find(folders.begin(), folders.end(), f) == folders.end()) {
            folders.push_back(f);
        }
    };
    const bool has_forced_folder = (forced_voice_folder != nullptr && forced_voice_folder[0] != L'\0');
    if (has_forced_folder) {
        push_unique_folder(forced_voice_folder);
        push_unique_folder(L"Witch");
    } else {
        if (char_idx != 0xFFFFu) {
            push_unique_folder(L"CharIdx_" + std::to_wstring(char_idx));
        }
        if (!spouse_name.empty()) {
            // Map internal Witch Store character names to their canonical Witch voice-pack folder names
            // (verified from 0006 funcnpc_witchstore_* voice banks: Power=Areciel, Wisdom=Elowen, Goodness=Bari, Modesty=Lyseleah).
            std::string low_name;
            low_name.reserve(spouse_name.size());
            for (char c : spouse_name) {
                low_name.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            if (low_name.find("witch") != std::string::npos) {
                if (low_name.find("power") != std::string::npos || low_name.find("areciel") != std::string::npos) {
                    push_unique_folder(L"Character_Areciel");
                } else if (low_name.find("wisdom") != std::string::npos || low_name.find("elowen") != std::string::npos) {
                    push_unique_folder(L"Character_Elowen");
                } else if (low_name.find("goodness") != std::string::npos || low_name.find("bari") != std::string::npos) {
                    push_unique_folder(L"Character_Bari");
                } else if (low_name.find("modesty") != std::string::npos || low_name.find("lyseleah") != std::string::npos) {
                    push_unique_folder(L"Character_Lyseleah");
                }
            }
            const std::wstring clean_name = widen_ascii_safe(spouse_name);
            if (!clean_name.empty()) {
                push_unique_folder(L"Character_" + clean_name);
            }
        }
        if (is_witch_spouse) {
            push_unique_folder(L"Witch");
        }
        push_unique_folder(L"Default");
    }

    auto try_join = [&](const std::wstring& sub, const std::wstring& file) -> std::wstring {
        std::wstring p = voices_dir;
        if (!p.empty() && p.back() != L'\\' && p.back() != L'/') {
            p.push_back(L'\\');
        }
        p.append(sub);
        p.push_back(L'\\');
        p.append(file);
        return file_exists_non_dir(p) ? p : std::wstring{};
    };

    // Priority 1: Exact text-hash clip in most-specific folder (emotion-qualified first for mood variants).
    if (!emo_hash_file.empty()) {
        for (const auto& folder : folders) {
            if (std::wstring hit = try_join(folder, emo_hash_file); !hit.empty()) {
                return hit;
            }
        }
    }
    for (const auto& folder : folders) {
        if (std::wstring hit = try_join(folder, hash_file); !hit.empty()) {
            return hit;
        }
    }
    // Priority 2: Human-friendly 1-based slot clip (<Event>_01.wav or <Event>_<Emotion>_01.wav) in most-specific folder.
    if (!slot_file.empty()) {
        for (const auto& folder : folders) {
            if (std::wstring hit = try_join(folder, slot_file); !hit.empty()) {
                return hit;
            }
        }
        // Priority 3 (base events only): If the installed VoicePack has fewer clips than the expanded text pool
        // (e.g. VoicePack v2.2.0 with 6 clips/event vs v2.3.0+ 10-line [Witch] pools), wrap into available slots.
        if (!is_mood_variant) {
            for (const auto& folder : folders) {
                if (try_join(folder, format_slot_name(ev_key, 0u)).empty()) {
                    continue;
                }
                size_t avail = 1u;
                while (avail < 16u && !try_join(folder, format_slot_name(ev_key, avail)).empty()) {
                    ++avail;
                }
                if (std::wstring hit = try_join(folder, format_slot_name(ev_key, line_index % avail)); !hit.empty()) {
                    return hit;
                }
            }
        }
    }
    return {};
}

constexpr size_t kMaxLipEnvBuckets = 2304u; // Covers >46 seconds at 50 Hz (45s hard clip cap = 2250 buckets).

struct LipSyncSeqlockState {
    std::atomic<uint32_t> seq{0u};
    uint64_t start_ms = 0;
    uint32_t duration_ms = 0;
    uint32_t count = 0;
    uint8_t env[kMaxLipEnvBuckets]{};
};

struct SpouseVoicePlayer::Impl {
    using FnWaveOutOpen = MMRESULT(WINAPI*)(LPHWAVEOUT, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
    using FnWaveOutPrepareHeader = MMRESULT(WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
    using FnWaveOutWrite = MMRESULT(WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
    using FnWaveOutReset = MMRESULT(WINAPI*)(HWAVEOUT);
    using FnWaveOutUnprepareHeader = MMRESULT(WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
    using FnWaveOutClose = MMRESULT(WINAPI*)(HWAVEOUT);

    SRWLOCK audio_lock = SRWLOCK_INIT;

    HMODULE sys_winmm = nullptr;
    bool api_attempted = false;
    FnWaveOutOpen fn_open = nullptr;
    FnWaveOutPrepareHeader fn_prepare = nullptr;
    FnWaveOutWrite fn_write = nullptr;
    FnWaveOutReset fn_reset = nullptr;
    FnWaveOutUnprepareHeader fn_unprepare = nullptr;
    FnWaveOutClose fn_close = nullptr;

    HWAVEOUT hwo = nullptr;
    WAVEFORMATEX open_wf_{};
    WAVEHDR whdr{};
    bool header_prepared = false;
    std::vector<int16_t> active_pcm;

    // Lock-free seqlock POD snapshot read concurrently by IPoseModifier animation thread (zero locks, zero allocations).
    LipSyncSeqlockState lip{};

    void publish_lip_sync_clear() noexcept {
        const uint32_t s = lip.seq.load(std::memory_order_relaxed);
        lip.seq.store(s + 1u, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        lip.start_ms = 0;
        lip.duration_ms = 0;
        lip.count = 0;
        std::atomic_thread_fence(std::memory_order_release);
        lip.seq.store(s + 2u, std::memory_order_release);
    }

    void publish_lip_sync_envelope(uint64_t start_ms, uint32_t duration_ms, const std::vector<uint8_t>& env_vec) noexcept {
        const uint32_t n = static_cast<uint32_t>(std::min<size_t>(env_vec.size(), kMaxLipEnvBuckets));
        const uint32_t s = lip.seq.load(std::memory_order_relaxed);
        lip.seq.store(s + 1u, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        lip.start_ms = start_ms;
        lip.duration_ms = duration_ms;
        lip.count = n;
        if (n > 0u) {
            std::memcpy(lip.env, env_vec.data(), n);
        }
        std::atomic_thread_fence(std::memory_order_release);
        lip.seq.store(s + 2u, std::memory_order_release);
    }

    bool ensure_winmm_loaded() noexcept {
        if (api_attempted) {
            return fn_open && fn_prepare && fn_write && fn_reset && fn_unprepare && fn_close;
        }
        api_attempted = true;
        // Load System32\winmm.dll by full path so we never recurse into our bin64\winmm.dll ASI loader proxy.
        wchar_t sys_dir[MAX_PATH]{};
        const UINT len = GetSystemDirectoryW(sys_dir, MAX_PATH);
        if (len == 0u || len >= MAX_PATH) {
            return false;
        }
        std::wstring path(sys_dir, len);
        if (!path.empty() && path.back() != L'\\') {
            path.push_back(L'\\');
        }
        path.append(L"winmm.dll");
        sys_winmm = LoadLibraryW(path.c_str());
        if (!sys_winmm) {
            return false;
        }
        fn_open = reinterpret_cast<FnWaveOutOpen>(GetProcAddress(sys_winmm, "waveOutOpen"));
        fn_prepare = reinterpret_cast<FnWaveOutPrepareHeader>(GetProcAddress(sys_winmm, "waveOutPrepareHeader"));
        fn_write = reinterpret_cast<FnWaveOutWrite>(GetProcAddress(sys_winmm, "waveOutWrite"));
        fn_reset = reinterpret_cast<FnWaveOutReset>(GetProcAddress(sys_winmm, "waveOutReset"));
        fn_unprepare = reinterpret_cast<FnWaveOutUnprepareHeader>(GetProcAddress(sys_winmm, "waveOutUnprepareHeader"));
        fn_close = reinterpret_cast<FnWaveOutClose>(GetProcAddress(sys_winmm, "waveOutClose"));
        return fn_open && fn_prepare && fn_write && fn_reset && fn_unprepare && fn_close;
    }

    bool format_matches_open(const WAVEFORMATEX& wf) const noexcept {
        return hwo != nullptr &&
            open_wf_.wFormatTag == wf.wFormatTag &&
            open_wf_.nChannels == wf.nChannels &&
            open_wf_.nSamplesPerSec == wf.nSamplesPerSec &&
            open_wf_.wBitsPerSample == wf.wBitsPerSample;
    }

    void stop_playback_keep_device_locked() noexcept {
        publish_lip_sync_clear();

        if (hwo && header_prepared) {
            if ((whdr.dwFlags & WHDR_DONE) == 0 && fn_reset) {
                fn_reset(hwo);
            }
            if (fn_unprepare) {
                fn_unprepare(hwo, &whdr, sizeof(WAVEHDR));
            }
            header_prepared = false;
        }
        std::memset(&whdr, 0, sizeof(whdr));
        active_pcm.clear();
    }

    void close_device_locked() noexcept {
        publish_lip_sync_clear();

        if (hwo) {
            if (fn_reset) {
                fn_reset(hwo);
            }
            if (header_prepared && fn_unprepare) {
                fn_unprepare(hwo, &whdr, sizeof(WAVEHDR));
                header_prepared = false;
            }
            if (fn_close) {
                fn_close(hwo);
            }
            hwo = nullptr;
        }
        std::memset(&open_wf_, 0, sizeof(open_wf_));
        std::memset(&whdr, 0, sizeof(whdr));
        active_pcm.clear();
    }
};

SpouseVoicePlayer::SpouseVoicePlayer() : impl_(new Impl()) {}

SpouseVoicePlayer::~SpouseVoicePlayer() {
    if (impl_) {
        AcquireSRWLockExclusive(&impl_->audio_lock);
        impl_->close_device_locked();
        ReleaseSRWLockExclusive(&impl_->audio_lock);
        delete impl_;
        impl_ = nullptr;
    }
}

void SpouseVoicePlayer::stop() noexcept {
    if (!impl_) {
        return;
    }
    AcquireSRWLockExclusive(&impl_->audio_lock);
    impl_->stop_playback_keep_device_locked();
    ReleaseSRWLockExclusive(&impl_->audio_lock);
}

bool SpouseVoicePlayer::play_wav_file(
    const std::wstring& wav_path,
    uint32_t volume_pct,
    uint64_t now_ms,
    uint32_t& out_duration_ms) {
    (void)now_ms;
    out_duration_ms = 0;
    if (!impl_ || wav_path.empty() || volume_pct == 0u) {
        return false;
    }

    std::ifstream in(wav_path.c_str(), std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return false;
    }
    const std::streamoff sz = in.tellg();
    if (sz < 44 || sz > 16 * 1024 * 1024) {
        return false;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(raw.data()), sz)) {
        return false;
    }

    ParsedVoiceWav parsed = parse_pcm16_wav_bytes(raw.data(), raw.size());
    if (!parsed.valid || parsed.pcm16.empty()) {
        return false;
    }

    const float gain = std::clamp(static_cast<float>(volume_pct) / 100.0f, 0.0f, 1.5f);
    if (std::fabs(gain - 1.0f) > 1e-3f) {
        for (int16_t& s : parsed.pcm16) {
            const float scaled = std::clamp(static_cast<float>(s) * gain, -32767.0f, 32767.0f);
            s = static_cast<int16_t>(std::lround(scaled));
        }
    }

    AcquireSRWLockExclusive(&impl_->audio_lock);

    if (!impl_->ensure_winmm_loaded()) {
        impl_->close_device_locked();
        ReleaseSRWLockExclusive(&impl_->audio_lock);
        return false;
    }

    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = parsed.channels;
    wf.nSamplesPerSec = parsed.sample_rate;
    wf.wBitsPerSample = parsed.bits_per_sample;
    wf.nBlockAlign = static_cast<WORD>(parsed.channels * (parsed.bits_per_sample / 8u));
    wf.nAvgBytesPerSec = parsed.sample_rate * wf.nBlockAlign;

    const bool reused_device = impl_->format_matches_open(wf);
    if (reused_device) {
        impl_->stop_playback_keep_device_locked();
    } else {
        impl_->close_device_locked();
    }

    auto try_submit_pcm = [&](bool allow_open) -> bool {
        if (!impl_->hwo) {
            if (!allow_open) {
                return false;
            }
            HWAVEOUT hwo = nullptr;
            if (impl_->fn_open(&hwo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !hwo) {
                return false;
            }
            impl_->hwo = hwo;
            impl_->open_wf_ = wf;
        }
        std::memset(&impl_->whdr, 0, sizeof(WAVEHDR));
        impl_->whdr.lpData = reinterpret_cast<LPSTR>(impl_->active_pcm.data());
        impl_->whdr.dwBufferLength = static_cast<DWORD>(impl_->active_pcm.size() * sizeof(int16_t));
        if (impl_->fn_prepare(impl_->hwo, &impl_->whdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            return false;
        }
        impl_->header_prepared = true;
        if (impl_->fn_write(impl_->hwo, &impl_->whdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            return false;
        }
        return true;
    };

    impl_->active_pcm = std::move(parsed.pcm16);
    bool submitted = try_submit_pcm(!reused_device);
    if (!submitted && reused_device) {
        // Audio endpoint may have changed (e.g. headset plugged/unplugged); reopen once and retry.
        std::vector<int16_t> retry_pcm = std::move(impl_->active_pcm);
        impl_->close_device_locked();
        impl_->active_pcm = std::move(retry_pcm);
        submitted = try_submit_pcm(true);
    }
    if (!submitted) {
        impl_->close_device_locked();
        ReleaseSRWLockExclusive(&impl_->audio_lock);
        return false;
    }

    // Stamp lip-sync start right after waveOutWrite succeeds so animation stays locked to actual audio output.
    impl_->publish_lip_sync_envelope(GetTickCount64(), parsed.duration_ms, parsed.lip_envelope_50hz);

    out_duration_ms = parsed.duration_ms;
    ReleaseSRWLockExclusive(&impl_->audio_lock);
    return true;
}

bool SpouseVoicePlayer::is_playing(uint64_t now_ms) const noexcept {
    if (!impl_) {
        return false;
    }
    const auto& lip = impl_->lip;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t s1 = lip.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            continue;
        }
        const uint64_t start = lip.start_ms;
        const uint32_t dur = lip.duration_ms;
        const uint32_t cnt = lip.count;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (lip.seq.load(std::memory_order_acquire) == s1) {
            return start != 0 && cnt > 0u && now_ms >= start && (now_ms - start) < static_cast<uint64_t>(dur);
        }
    }
    return false;
}

bool SpouseVoicePlayer::sample_lip_sync(uint64_t now_ms, float& out_mouth_open, float& out_lip_round) const noexcept {
    out_mouth_open = 0.0f;
    out_lip_round = 0.0f;
    if (!impl_) {
        return false;
    }
    const auto& lip = impl_->lip;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t s1 = lip.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            continue;
        }
        const uint64_t start = lip.start_ms;
        const uint32_t dur = lip.duration_ms;
        const uint32_t n = std::min<uint32_t>(lip.count, static_cast<uint32_t>(kMaxLipEnvBuckets));
        if (start == 0 || n == 0u || now_ms < start) {
            std::atomic_thread_fence(std::memory_order_acquire);
            if (lip.seq.load(std::memory_order_acquire) == s1) {
                return false;
            }
            continue;
        }
        const uint64_t elapsed_ms = now_ms - start;
        if (elapsed_ms >= static_cast<uint64_t>(dur) + 80ull) {
            std::atomic_thread_fence(std::memory_order_acquire);
            if (lip.seq.load(std::memory_order_acquire) == s1) {
                return false;
            }
            continue;
        }
        const float fidx = static_cast<float>(elapsed_ms) * 0.05f; // 50 Hz = 1 bucket per 20 ms
        const uint32_t i0 = std::min<uint32_t>(static_cast<uint32_t>(fidx), n - 1u);
        const uint32_t i1 = std::min<uint32_t>(i0 + 1u, n - 1u);
        const uint32_t ir = (i0 >= 2u) ? (i0 - 2u) : 0u;
        const uint8_t b0 = lip.env[i0];
        const uint8_t b1 = lip.env[i1];
        const uint8_t br = lip.env[ir];
        std::atomic_thread_fence(std::memory_order_acquire);
        if (lip.seq.load(std::memory_order_acquire) == s1) {
            const float frac = std::clamp(fidx - static_cast<float>(i0), 0.0f, 1.0f);
            const float v0 = static_cast<float>(b0) / 255.0f;
            const float v1 = static_cast<float>(b1) / 255.0f;
            const float open = v0 + (v1 - v0) * frac;
            const float vr = static_cast<float>(br) / 255.0f;
            const float round = std::clamp(
                0.55f * vr + 0.45f * open * (0.5f + 0.5f * std::sin(static_cast<float>(elapsed_ms) * 0.011f)),
                0.0f, 1.0f);
            out_mouth_open = std::clamp(open, 0.0f, 1.0f);
            out_lip_round = round;
            return out_mouth_open > 0.005f;
        }
    }
    return false;
}

} // namespace nax::sj
