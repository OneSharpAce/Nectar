#include "nectar/core/sound.h"

#include "nectar/core/scene.h"
#include "nectar/core/settings.h"
#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstring>

namespace nectar::core {
namespace {

namespace fmt = nectar::formats;

std::uint32_t chan_bytes(std::uint32_t samples) { return fmt::adpcm_bytes(samples); }

} // namespace

// ---- SoundPack -------------------------------------------------------------

bool SoundPack::open(const char* path) {
    close();
    std::snprintf(path_, sizeof path_, "%s", path);
    if (!fs::open_file(path, &file_)) return false;
    // The header and section table, then everything up to DATA.
    fmt::FileHeader h{};
    if (!fs::read_at(&file_, 0, &h, sizeof h) || h.magic != fmt::kMagic || h.kind != fmt::kKindSound ||
        h.version != fmt::kSoundVersion || h.section_count == 0 || h.section_count > 16) {
        platform::log("sound: %s isn't a sound pack (convert again)", path);
        close();
        return false;
    }
    fmt::SectionEntry table[16];
    if (!fs::read_at(&file_, sizeof h, table, h.section_count * sizeof(fmt::SectionEntry))) {
        close();
        return false;
    }
    data_start_ = 0;
    for (int i = 0; i < h.section_count; ++i) {
        if (table[i].id == fmt::kSectionSoundData) data_start_ = table[i].offset;
    }
    if (data_start_ == 0 || data_start_ > file_.size) {
        close();
        return false;
    }
    head_.resize(data_start_);
    if (!fs::read_at(&file_, 0, head_.data(), data_start_)) {
        close();
        return false;
    }
    view_ = fmt::FileView{head_.data(), head_.size()};
    // The sections used here lie in what was read (the container's STR,
    // empty, comes after DATA).
    for (int i = 0; i < h.section_count; ++i) {
        const bool used = table[i].id == fmt::kSectionClips || table[i].id == fmt::kSectionChannels ||
                          table[i].id == fmt::kSectionClipNames;
        if (used && table[i].offset + table[i].size > data_start_) {
            platform::log("sound: %s: a section after its audio (convert again)", path);
            close();
            return false;
        }
    }
    clips_ = static_cast<const fmt::SoundClip*>(view_.section(fmt::kSectionClips, sizeof(fmt::SoundClip), &clip_count_));
    channels_ = static_cast<const fmt::SoundChannel*>(view_.section(fmt::kSectionChannels, sizeof(fmt::SoundChannel), &channel_count_));
    if (!clips_ || !channels_) {
        close();
        return false;
    }
    return true;
}

void SoundPack::close() {
    fs::close_file(&file_);
    head_.clear();
    head_.shrink_to_fit();
    view_ = {};
    clips_ = nullptr;
    channels_ = nullptr;
    clip_count_ = channel_count_ = 0;
}

int SoundPack::find(const char* name) const {
    // CLIP is sorted by the name's hash.
    const std::uint32_t h = fmt::name_hash(name);
    std::size_t lo = 0, hi = clip_count_;
    while (lo < hi) {
        const std::size_t mid = (lo + hi) / 2;
        if (clips_[mid].name_hash < h) lo = mid + 1;
        else hi = mid;
    }
    std::size_t n = 0;
    const char* names = static_cast<const char*>(view_.section(fmt::kSectionClipNames, 1, &n));
    for (std::size_t i = lo; i < clip_count_ && clips_[i].name_hash == h; ++i) {
        if (names && clips_[i].name_str < n && std::strcmp(names + clips_[i].name_str, name) == 0) return static_cast<int>(i);
    }
    return -1;
}

const char* SoundPack::name(int i) const {
    std::size_t n = 0;
    const char* names = static_cast<const char*>(view_.section(fmt::kSectionClipNames, 1, &n));
    return names && clips_[i].name_str < n ? names + clips_[i].name_str : "";
}

audio::Clip SoundPack::desc(int i) const {
    const fmt::SoundClip& c = clips_[i];
    audio::Clip d;
    d.rate = c.rate;
    d.samples = c.samples;
    d.channels = c.channels;
    d.loops = (c.flags & fmt::kSoundLoops) != 0;
    for (int k = 0; k < c.channels && k < 2 && c.first_channel + static_cast<std::uint32_t>(k) < channel_count_; ++k) {
        const fmt::SoundChannel& ch = channels_[c.first_channel + static_cast<std::uint32_t>(k)];
        std::memcpy(d.start[k].coefs, ch.coefs, sizeof ch.coefs);
        d.start[k].ps = ch.ps;
        d.start[k].hist1 = ch.hist1;
        d.start[k].hist2 = ch.hist2;
        d.start[k].loop_ps = ch.loop_ps;
        d.start[k].loop_hist1 = ch.loop_hist1;
        d.start[k].loop_hist2 = ch.loop_hist2;
    }
    return d;
}

bool SoundPack::load(int i, std::uint8_t* out[2]) {
    const fmt::SoundClip& c = clips_[i];
    const std::uint32_t bytes = chan_bytes(c.samples);
    out[0] = out[1] = nullptr;
    for (int k = 0; k < c.channels; ++k) {
        out[k] = static_cast<std::uint8_t*>(audio::alloc(bytes));
        if (!out[k]) {
            audio::free(out[0]);
            out[0] = nullptr;
            return false;
        }
    }
    if (c.channels == 1) {
        if (fs::read_at(&file_, data_start_ + c.data_offset, out[0], bytes)) return true;
    } else {
        // The blocks take turns: read them all, then each channel's whole.
        std::vector<std::uint8_t> both(static_cast<std::size_t>(bytes) * 2);
        if (fs::read_at(&file_, data_start_ + c.data_offset, both.data(), bytes * 2)) {
            std::uint32_t at = 0, src = 0;
            while (at < bytes) {
                const std::uint32_t len = bytes - at < fmt::kSoundBlockBytes ? bytes - at : fmt::kSoundBlockBytes;
                std::memcpy(out[0] + at, &both[src], len);
                std::memcpy(out[1] + at, &both[src + len], len);
                src += len * 2;
                at += len;
            }
            return true;
        }
    }
    audio::free(out[0]);
    audio::free(out[1]);
    out[0] = out[1] = nullptr;
    return false;
}

// ---- sounds.txt ------------------------------------------------------------

const SoundTable::Music* SoundTable::location_music(int location, int daytime) const {
    for (const Music& m : music) {
        if (m.location == location && m.daytime == daytime) return &m;
    }
    return nullptr;
}

void Sounds::load_table() {
    char path[96];
    std::snprintf(path, sizeof path, "%s/sounds.txt", Scene::content_dir());
    fs::File f;
    if (!fs::open_file(path, &f)) {
        platform::log("sound: no %s (convert again)", path);
        return;
    }
    std::string text(f.size, '\0');
    const bool ok = fs::read_open_file(&f, text.data());
    fs::close_file(&f);
    if (!ok) return;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        char a[96] = "", b[96] = "";
        int x = 0, y = 0;
        float v = 1;
        if (std::sscanf(line.c_str(), "music %d %d %95s %f", &x, &y, a, &v) == 4) {
            table_.music.push_back({x, y, a, v});
        } else if (std::sscanf(line.c_str(), "voice %d %f", &x, &v) == 2) {
            table_.voice_volume[x] = v;
        } else if (std::sscanf(line.c_str(), "sexvoice %d %f", &x, &v) == 2) {
            table_.sex_volume[x] = v;
        } else if (std::sscanf(line.c_str(), "ui %95s %95s", a, b) == 2) {
            table_.ui[a] = b;
        } else if (std::sscanf(line.c_str(), "boop %95s", a) == 1) {
            table_.boops.push_back(a);
        } else if (std::sscanf(line.c_str(), "title %95s %f", a, &v) == 2) {
            table_.title_clip = a;
            table_.title_volume = v;
        }
    }
    platform::log("sound: sounds.txt: %d music, %d voices, %d panel sounds, %d boops", static_cast<int>(table_.music.size()),
                  static_cast<int>(table_.voice_volume.size()), static_cast<int>(table_.ui.size()),
                  static_cast<int>(table_.boops.size()));
}

// ---- Sounds ----------------------------------------------------------------

void Sounds::init(const Settings* settings) {
    settings_ = settings;
    ready_ = audio::init();
    if (!ready_) return;
    load_table();
    // Every sound effect, loaded once (about 3 MB).
    char path[96];
    std::snprintf(path, sizeof path, "%s/sounds/sfx.snd", Scene::content_dir());
    if (!sfx_.open(path)) {
        platform::log("sound: no %s (convert again)", path);
        return;
    }
    sfx_data_.assign(static_cast<std::size_t>(sfx_.count()) * 2, nullptr);
    std::uint32_t bytes = 0;
    for (int i = 0; i < sfx_.count(); ++i) {
        if (sfx_.load(i, &sfx_data_[static_cast<std::size_t>(i) * 2])) {
            bytes += chan_bytes(sfx_.clip(i).samples) * sfx_.clip(i).channels;
        }
    }
    platform::log("sound: %d sound effects loaded (%.2f MB)", sfx_.count(), bytes / 1048576.0);
}

void Sounds::shutdown() {
    stop_music();
    stop_voice();
    for (Playing& p : sounds_) free_playing(p);
    sounds_.clear();
    for (std::uint8_t* d : sfx_data_) audio::free(d);
    sfx_data_.clear();
    sfx_.close();
    voices_.close();
    music_.close();
    audio::shutdown();
    ready_ = false;
}

float Sounds::category_volume(SoundCategory c) const {
    if (!settings_) return 1;
    switch (c) {
        case SoundCategory::Music: return static_cast<float>(settings_->music_volume) / 10.0f;
        case SoundCategory::Sound: return static_cast<float>(settings_->sound_volume) / 10.0f;
        case SoundCategory::Voice:
        case SoundCategory::VoiceAlt:
            // Full voice: the boops are off; Boops: the voice is.
            if ((c == SoundCategory::Voice) == (settings_->voice == VoiceMode::Boops)) return 0;
            return static_cast<float>(settings_->voice_volume) / 10.0f;
    }
    return 1;
}

void Sounds::free_playing(Playing& p) {
    if (p.voice >= 0) audio::stop(p.voice);
    p.voice = -1;
    for (std::uint8_t*& m : p.memory) {
        audio::free(m);
        m = nullptr;
    }
}

void Sounds::update() {
    if (!ready_) return;
    if (level_ != level_to_) {
        const float t = level_seconds_ > 0 ? static_cast<float>(platform::now_us() - level_start_us_) / 1e6f / level_seconds_ : 1;
        level_ = t >= 1 ? level_to_ : level_from_ + (level_to_ - level_from_) * t;
        if (fade_seconds_ == 0 && music_play_.voice >= 0) {
            audio::set_volume(music_play_.voice, music_play_.volume * category_volume(SoundCategory::Music) * level_);
        }
    }
    if (fade_seconds_ > 0) {
        const float t = static_cast<float>(platform::now_us() - fade_start_us_) / 1e6f;
        if (t >= fade_seconds_) {
            fade_seconds_ = 0;
            stop_music();
        } else if (music_play_.voice >= 0) {
            audio::set_volume(music_play_.voice, fade_from_ * (1 - t / fade_seconds_));
        }
    }
    if (voice_.voice >= 0 && !audio::playing(voice_.voice)) {
        // Ended: logged if well short of its length.
        if (voice_heard() < voice_seconds_ - 0.3f) {
            platform::log("voice: %s ended early at %.2f of %.2f s", voice_clip_.c_str(), voice_heard(), voice_seconds_);
        }
        free_playing(voice_);
    }
    for (std::size_t i = 0; i < sounds_.size();) {
        if (!audio::playing(sounds_[i].voice)) {
            free_playing(sounds_[i]);
            sounds_.erase(sounds_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

void Sounds::refresh() {
    if (!ready_) return;
    auto apply = [&](const Playing& p) {
        if (p.voice >= 0) audio::set_volume(p.voice, p.volume * category_volume(p.category) * (p.category == SoundCategory::Music ? level_ : 1.0f));
    };
    apply(music_play_);
    apply(voice_);
    for (const Playing& p : sounds_) apply(p);
}

void Sounds::play_music(const char* clip, float volume) {
    if (!ready_) return;
    if (music_clip_ == clip && audio::playing(music_play_.voice) && fade_seconds_ == 0) {
        music_play_.volume = volume;
        audio::set_volume(music_play_.voice, volume * category_volume(SoundCategory::Music) * level_);
        return;
    }
    stop_music();
    char path[96];
    std::snprintf(path, sizeof path, "%s/sounds/music/%s.snd", Scene::content_dir(), clip);
    if (!music_.open(path)) {
        platform::log("sound: no %s", path);
        return;
    }
    const int i = music_.find(clip);
    if (i < 0) return;
    music_play_.category = SoundCategory::Music;
    music_play_.volume = volume;
    // The stream reads the file through a handle of its own.
    music_play_.voice = audio::play_stream(music_.desc(i), path, music_.file_offset(i), volume * category_volume(SoundCategory::Music) * level_);
    music_.close();
    music_clip_ = clip;
    platform::log("sound: music %s", clip);
}

void Sounds::stop_music() {
    free_playing(music_play_);
    music_clip_.clear();
    fade_seconds_ = 0;
}

void Sounds::fade_music(float seconds) {
    if (music_play_.voice < 0 || fade_seconds_ > 0) return;
    if (seconds <= 0) {
        stop_music();
        return;
    }
    fade_from_ = music_play_.volume * category_volume(SoundCategory::Music) * level_;
    fade_seconds_ = seconds;
    fade_start_us_ = platform::now_us();
}

void Sounds::music_level(float level, float seconds) {
    level_from_ = level_;
    level_to_ = level;
    level_seconds_ = seconds;
    level_start_us_ = platform::now_us();
    if (seconds <= 0) level_ = level;
}

void Sounds::play_title_music() {
    if (!table_.title_clip.empty()) play_music(table_.title_clip.c_str(), table_.title_volume);
}

void Sounds::play_location_music(int location, int daytime) {
    if (const SoundTable::Music* m = table_.location_music(location, daytime)) play_music(m->clip.c_str(), m->volume);
}

void Sounds::play_ui(const char* key) {
    const auto it = table_.ui.find(key);
    if (it != table_.ui.end()) play_sound(it->second.c_str());
}

void Sounds::play_boop() {
    if (table_.boops.empty() || category_volume(SoundCategory::VoiceAlt) <= 0) return;
    boop_seed_ = boop_seed_ * 1103515245u + 12345u;
    const std::string& clip = table_.boops[(boop_seed_ >> 16) % table_.boops.size()];
    const int i = sfx_.find(clip.c_str());
    if (i < 0 || !sfx_data_[static_cast<std::size_t>(i) * 2]) return;
    const std::uint8_t* const data[2] = {sfx_data_[static_cast<std::size_t>(i) * 2], sfx_data_[static_cast<std::size_t>(i) * 2 + 1]};
    Playing p;
    p.category = SoundCategory::VoiceAlt;
    p.volume = 1;
    p.voice = audio::play(sfx_.desc(i), data, category_volume(SoundCategory::VoiceAlt));
    if (p.voice >= 0) sounds_.push_back(p);
}

void Sounds::play_sound(const char* clip, float volume) {
    if (!ready_ || !sfx_.is_open() || !clip || !*clip) return;
    const int i = sfx_.find(clip);
    if (i < 0 || !sfx_data_[static_cast<std::size_t>(i) * 2]) {
        platform::log("sound: no sound effect %s", clip);
        return;
    }
    const std::uint8_t* const data[2] = {sfx_data_[static_cast<std::size_t>(i) * 2], sfx_data_[static_cast<std::size_t>(i) * 2 + 1]};
    Playing p;
    p.category = SoundCategory::Sound;
    p.volume = volume;
    p.voice = audio::play(sfx_.desc(i), data, volume * category_volume(SoundCategory::Sound));
    if (p.voice >= 0) sounds_.push_back(p);
}

void Sounds::play_voice(const char* girl, const char* clip, float volume) {
    if (!ready_) return;
    if (voice_playing()) {
        platform::log("voice: %s cut at %.2f of %.2f s by %s", voice_clip_.c_str(), voice_heard(), voice_seconds_, clip);
    }
    free_playing(voice_);
    if (voices_girl_ != girl || !voices_.is_open()) {
        char path[96];
        std::snprintf(path, sizeof path, "%s/sounds/voices/%s.snd", Scene::content_dir(), girl);
        voices_girl_ = girl;
        if (!voices_.open(path)) {
            platform::log("sound: no %s", path);
            return;
        }
    }
    const int i = voices_.find(clip);
    if (i < 0) {
        platform::log("sound: no voice %s", clip);
        return;
    }
    voice_.category = SoundCategory::Voice;
    voice_.volume = volume;
    // Streamed: read on the sound thread, so the line's start costs no frame.
    voice_.voice = audio::play_stream(voices_.desc(i), voices_.path(), voices_.file_offset(i),
                                      volume * category_volume(SoundCategory::Voice));
    const audio::Clip& c = voices_.desc(i);
    voice_clip_ = clip;
    voice_seconds_ = c.rate ? static_cast<float>(c.samples) / static_cast<float>(c.rate) : 0;
    voice_start_us_ = platform::now_us();
    voice_paused_us_ = voice_pause_at_us_ = 0;
    // A line begun while the game is paused (the phone or START's menu
    // open, e.g. her first line as the arrival ends behind the phone) waits
    // with it, as the PC's paused dialog does.
    if (voice_held_ && voice_.voice >= 0) {
        audio::set_paused(voice_.voice, true);
        voice_pause_at_us_ = voice_start_us_;
    }
    platform::log("voice: %s (%.2f s)%s%s", clip, voice_seconds_, voice_.voice < 0 ? ": didn't start" : "",
                  voice_held_ && voice_.voice >= 0 ? " (held: the game is paused)" : "");
}

float Sounds::voice_heard() const {
    const std::uint64_t now = voice_pause_at_us_ ? voice_pause_at_us_ : platform::now_us();
    return static_cast<float>(now - voice_start_us_ - voice_paused_us_) / 1e6f;
}

void Sounds::stop_voice(const char* why) {
    if (why && voice_playing()) platform::log("voice: %s stopped at %.2f of %.2f s (%s)", voice_clip_.c_str(), voice_heard(), voice_seconds_, why);
    free_playing(voice_);
}

void Sounds::pause_voice(bool paused) {
    voice_held_ = paused; // (a voice started meanwhile waits too: play_voice)
    if (voice_.voice < 0) return;
    audio::set_paused(voice_.voice, paused);
    if (paused && !voice_pause_at_us_) voice_pause_at_us_ = platform::now_us();
    else if (!paused && voice_pause_at_us_) {
        voice_paused_us_ += platform::now_us() - voice_pause_at_us_;
        voice_pause_at_us_ = 0;
    }
}

bool Sounds::voice_playing() const { return voice_.voice >= 0 && audio::playing(voice_.voice); }

} // namespace nectar::core
