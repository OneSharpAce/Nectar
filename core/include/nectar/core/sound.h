#pragma once
// The game's sounds: the PC's audio player over sound packs. A sound plays
// at its own volume times its category's setting / 10, as the PC; voices are
// silent with Boops on (the boops play instead, play_boop); looping music
// plays once however often it's asked for.

#include "nectar/formats/container.h"
#include "nectar/formats/sound.h"
#include "nectar/platform/audio.h"
#include "nectar/platform/fs.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nectar::core {

struct Settings;

// A pack's index (everything before its audio), the file kept open.
class SoundPack {
public:
    ~SoundPack() { close(); }
    bool open(const char* path);
    void close();
    bool is_open() const { return file_.handle != nullptr; }
    int find(const char* name) const; // clip index, or -1
    int count() const { return static_cast<int>(clip_count_); }
    const formats::SoundClip& clip(int i) const { return clips_[i]; }
    const char* name(int i) const;
    audio::Clip desc(int i) const;
    // A clip's channels, each whole, into sound memory (audio::alloc): out[c].
    bool load(int i, std::uint8_t* out[2]);
    // Where a clip's audio starts in the file (for streaming).
    std::uint32_t file_offset(int i) const { return data_start_ + clips_[i].data_offset; }
    const char* path() const { return path_; }

private:
    std::vector<std::uint8_t> head_;
    formats::FileView view_;
    const formats::SoundClip* clips_ = nullptr;
    const formats::SoundChannel* channels_ = nullptr;
    std::size_t clip_count_ = 0, channel_count_ = 0;
    std::uint32_t data_start_ = 0;
    fs::File file_;
    char path_[96] = "";
};

// The PC's sound categories: VoiceAlt is the boops (heard only with Boops on).
enum class SoundCategory { Music, Sound, Voice, VoiceAlt };

// sounds.txt: which clip plays when.
struct SoundTable {
    std::string title_clip; // the title screen's music
    float title_volume = 0.5f;
    struct Music {
        int location = 0, daytime = 0;
        std::string clip;
        float volume = 1;
    };
    std::vector<Music> music;               // a place's music by daytime, and its volume
    std::map<int, float> voice_volume;      // each girl's voice volume
    std::map<int, float> sex_volume;        // each girl's volume for the bonus round's sounds
    std::map<std::string, std::string> ui;  // a girl panel sound's key (sounds.txt) -> its clip
    std::vector<std::string> boops;         // the girl panel's boops
    const Music* location_music(int location, int daytime) const;
};

class Sounds {
public:
    void init(const Settings* settings);
    void shutdown();
    // Called once a frame: frees what finished playing.
    void update();
    // The settings changed (volumes, voice mode): playing sounds follow.
    void refresh();

    // As the PC plays music (looping, at `volume`): one track at a time,
    // the same one asked again goes on.
    void play_music(const char* clip, float volume);
    void stop_music();
    // Fades the music out over `seconds` (as the PC), then stops it.
    void fade_music(float seconds);
    // The music at `level` of its volume over `seconds` (as the PC turns it
    // down: 0.25 while the HunieBee phone is open).
    void music_level(float level, float seconds = 0.5f);
    void play_title_music();
    void play_location_music(int location, int daytime); // the place's, by daytime
    // A sound effect (sfx.snd, kept in memory); nullptr or "" plays nothing.
    void play_sound(const char* clip, float volume = 1.0f);
    // One of the panels' named sounds (its key in sounds.txt).
    void play_ui(const char* key);
    bool has_ui(const char* key) const { return table_.ui.count(key) != 0; }
    // A boop (Boops on: one of the girl panel's boops at random).
    void play_boop();
    const SoundTable& table() const { return table_; }
    // A girl's voice line (voices/<girl>.snd): the last one stops.
    void play_voice(const char* girl, const char* clip, float volume = 1.0f);
    // `why`: logged when it cuts a line short (a skip, a line with none).
    void stop_voice(const char* why = nullptr);
    bool voice_playing() const;
    // The voice line held or on again (the PC's pause: the phone open).
    void pause_voice(bool paused);

private:
    float category_volume(SoundCategory c) const;
    struct Playing {
        audio::Voice voice = -1;
        SoundCategory category = SoundCategory::Sound;
        float volume = 1;
        std::uint8_t* memory[2] = {}; // freed when it ends (voice lines)
    };
    void free_playing(Playing& p);
    void load_table();
    SoundTable table_;
    std::uint64_t fade_start_us_ = 0;
    float level_ = 1, level_from_ = 1, level_to_ = 1, level_seconds_ = 0;
    std::uint64_t level_start_us_ = 0;
    float fade_seconds_ = 0, fade_from_ = 0; // the music's fade (0: none)
    std::uint32_t boop_seed_ = 1;

    const Settings* settings_ = nullptr;
    bool ready_ = false;
    // sfx.snd, every clip loaded once.
    SoundPack sfx_;
    std::vector<std::uint8_t*> sfx_data_; // 2 per clip
    // The voice pack of the girl last heard.
    SoundPack voices_;
    std::string voices_girl_;
    // The line playing, for the log (which cut it, or did it end
    // early): its clip, its length, when it began, the time it spent paused.
    std::string voice_clip_;
    float voice_seconds_ = 0;
    std::uint64_t voice_start_us_ = 0, voice_paused_us_ = 0, voice_pause_at_us_ = 0;
    bool voice_held_ = false; // pause_voice(true) until (false): new voices start paused
    float voice_heard() const; // seconds of it played so far
    Playing voice_;
    // Music: the track playing and its pack.
    SoundPack music_;
    std::string music_clip_;
    Playing music_play_;
    std::vector<Playing> sounds_;
};

} // namespace nectar::core
