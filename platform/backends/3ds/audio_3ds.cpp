// 3DS sound output: ndsp (the DSP decodes the ADPCM and resamples it). Clips
// in memory play from one wave buffer per channel; streams (music, her voice
// lines) from 4 blocks per channel refilled by a thread of their own, below
// the main thread so it only reads while the main thread waits (for vsync,
// the GPU). That thread alone touches the SD card for them (opening a line's
// file takes 20-60 ms, too long for the main thread): it opens their files
// and keeps them open, and reads outside the lock, so the main thread never
// waits on the lock through a read.

#include "nectar/platform/audio.h"
#include "dsp_dump.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <3ds.h>

#include <cstdio>
#include <cstring>

namespace nectar::audio {
namespace {

constexpr int kChannels = 24;     // the DSP's
constexpr int kVoices = 24;
constexpr int kStreams = 3;       // music, a voice line, one spare
constexpr int kStreamBuffers = 4; // blocks read ahead per channel
constexpr std::uint32_t kBlockBytes = 0x2000;     // formats/sound.h kSoundBlockBytes
constexpr std::uint32_t kFrameBytes = 8, kFrameSamples = 14;

bool g_ready = false;

// The files streams read (the sound packs: the music, a girl's voices), opened
// once by the stream thread and kept (each open is a slow lookup on the SD
// card); read with offsets, so streams share them. The thread's alone.
constexpr int kFiles = 4;
struct OpenFile {
    char path[128] = {};
    fs::File file;
    bool open = false;
    unsigned used = 0; // when last taken (the oldest unused one is closed for another)
};
OpenFile g_files[kFiles];
unsigned g_file_clock = 0;

struct Stream {
    bool active = false;
    Clip clip;
    // Its file: play_stream asks (path, want_open), the thread opens it (an
    // index into g_files, -1 none) and drops it once the stream has stopped.
    char path[128] = {};
    bool want_open = false;
    int file = -1;
    unsigned serial = 0; // counts its starts: a block read for an earlier one isn't queued
    bool busy = false;   // the thread is reading for it, outside the lock
    std::uint32_t offset = 0;      // the clip's data in the file
    std::uint32_t chan_bytes = 0;  // one channel's ADPCM
    std::uint32_t next_block = 0;  // the next block to read
    std::uint8_t* buf[kStreamBuffers] = {}; // each: every channel's block, in turn
    ndspWaveBuf wb[kStreamBuffers][2] = {};
    ndspAdpcmData ctx[kStreamBuffers][2] = {};
    bool queued[kStreamBuffers] = {};
    bool ended = false;   // no loop, and the last block is queued
    bool wrapped = false; // back at the loop start: its context, not the start's
};

struct VoiceSlot {
    bool used = false;
    int ch[2] = {-1, -1};
    int channels = 1;
    float volume = 1;
    int stream = -1; // or played from memory:
    ndspWaveBuf wb[2] = {};
    ndspAdpcmData ctx[2] = {};
    unsigned serial = 0; // when it began (the oldest effect gives way to a stream)
    int gen = 0;         // its handle's count (a Voice is slot + kVoices * gen)
};
unsigned g_serial = 0;
int g_gen = 0;

VoiceSlot g_voice[kVoices];
Stream g_stream[kStreams];
bool g_ch_busy[kChannels] = {};
LightLock g_lock;
Thread g_thread = nullptr;
volatile bool g_stop = false;

// A handle's slot, or -1 once that sound is gone and the slot maybe another's
// (an effect cut short for a voice line, or finished and freed: its old
// handle must never touch the next sound there).
int slot_of(int h) {
    if (h < 0) return -1;
    const int i = h % kVoices;
    return g_voice[i].used && g_voice[i].gen == h / kVoices ? i : -1;
}
int handle_of(int i) { return i + kVoices * g_voice[i].gen; }
int next_gen() {
    g_gen = g_gen >= 1000000 ? 1 : g_gen + 1;
    return g_gen;
}
bool playing_slot(int i);

void set_mix(int ch, int side, int channels, float volume) {
    float mix[12] = {};
    if (channels == 1) {
        mix[0] = mix[1] = volume;
    } else {
        mix[side] = volume; // left channel left, right channel right
    }
    ndspChnSetMix(ch, mix);
}

void setup_channel(int ch, const Clip& clip, int side) {
    ndspChnReset(ch);
    ndspChnSetPaused(ch, false); // (a channel last held by set_paused)
    ndspChnSetInterp(ch, NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(ch, static_cast<float>(clip.rate));
    ndspChnSetFormat(ch, NDSP_FORMAT_ADPCM);
    u16 coefs[16];
    std::memcpy(coefs, clip.start[side].coefs, sizeof coefs);
    ndspChnSetAdpcmCoefs(ch, coefs);
}

bool take_channels(int n, int out[2]) {
    int got = 0;
    for (int c = 0; c < kChannels && got < n; ++c) {
        if (!g_ch_busy[c]) out[got++] = c;
    }
    if (got < n) return false;
    for (int i = 0; i < n; ++i) g_ch_busy[out[i]] = true;
    return true;
}

void release(VoiceSlot& v);

// Every sound effect that has finished gives its channels back (else a
// finished clip holds them until its slot comes round again, and slots only
// do once all 24 are taken: on a date the match sounds would keep every
// channel, and a voice line starting then would have none and play silent).
void reclaim() {
    for (int i = 0; i < kVoices; ++i) {
        if (g_voice[i].used && g_voice[i].stream < 0 && !playing_slot(i)) release(g_voice[i]);
    }
}

// Channels for a new sound: the free ones, else after the finished give theirs back.
bool take_channels_reclaiming(int n, int out[2]) {
    if (take_channels(n, out)) return true;
    reclaim();
    return take_channels(n, out);
}

// A stream's (a voice line, the music): as above, else the oldest playing
// sound effects stop to make room (the PC's AudioSource priorities: her
// lines over the effects; else combos' effects can hold all 24 channels and
// her line goes silent).
bool take_channels_for_stream(int n, int out[2]) {
    if (take_channels_reclaiming(n, out)) return true;
    for (int tries = 0; tries < kVoices; ++tries) {
        int oldest = -1;
        for (int i = 0; i < kVoices; ++i) {
            const VoiceSlot& v = g_voice[i];
            if (v.used && v.stream < 0 && (oldest < 0 || v.serial < g_voice[oldest].serial)) oldest = i;
        }
        if (oldest < 0) return false;
        release(g_voice[oldest]);
        if (take_channels(n, out)) return true;
    }
    return false;
}

void release(VoiceSlot& v) {
    for (int i = 0; i < v.channels; ++i) {
        if (v.ch[i] >= 0) {
            ndspChnWaveBufClear(v.ch[i]);
            g_ch_busy[v.ch[i]] = false;
        }
        v.ch[i] = -1;
    }
    if (v.stream >= 0) {
        Stream& s = g_stream[v.stream];
        s.active = false; // (its file: the thread lets it go)
        s.want_open = false;
    }
    v.stream = -1;
    v.used = false;
}

// A block to read for a stream (planned under the lock, read outside it,
// queued under it again if the stream is still the same start).
struct Plan {
    std::uint32_t k = 0, len = 0, file_at = 0;
    bool wrapped = false;
};

// The stream's next block for buffer b; false at the end (no loop).
bool plan_block(Stream& s, Plan* p) {
    if (s.ended) return false;
    const std::uint32_t blocks = (s.chan_bytes + kBlockBytes - 1) / kBlockBytes;
    std::uint32_t k = s.next_block;
    bool wrapped = s.wrapped;
    if (k >= blocks) {
        if (!s.clip.loops) {
            s.ended = true;
            return false;
        }
        k = 0;
        wrapped = true;
    }
    const std::uint32_t at = k * kBlockBytes;
    p->k = k;
    p->len = s.chan_bytes - at < kBlockBytes ? s.chan_bytes - at : kBlockBytes;
    p->file_at = s.offset + at * static_cast<std::uint32_t>(s.clip.channels);
    p->wrapped = wrapped;
    return true;
}

// Queues buffer b, read for plan p, on the stream's channels.
void queue_block(Stream& s, const VoiceSlot& v, int b, const Plan& p) {
    const int n = s.clip.channels;
    DSP_FlushDataCache(s.buf[b], p.len * static_cast<std::uint32_t>(n));
    const std::uint32_t first = p.k * (kBlockBytes / kFrameBytes) * kFrameSamples;
    std::uint32_t samples = p.len / kFrameBytes * kFrameSamples;
    if (first + samples > s.clip.samples) samples = s.clip.samples - first;
    for (int c = 0; c < n; ++c) {
        ndspWaveBuf& w = s.wb[b][c];
        std::memset(&w, 0, sizeof w);
        w.data_adpcm = s.buf[b] + p.len * static_cast<std::uint32_t>(c);
        w.nsamples = samples;
        w.looping = false;
        w.adpcm_data = nullptr; // the decoder goes on from the last block
        if (p.k == 0) {
            // The start, or back at the loop start: its context.
            const AdpcmStart& st = s.clip.start[c];
            ndspAdpcmData& x = s.ctx[b][c];
            x.index = p.wrapped ? st.loop_ps : st.ps;
            x.history0 = p.wrapped ? st.loop_hist1 : st.hist1;
            x.history1 = p.wrapped ? st.loop_hist2 : st.hist2;
            w.adpcm_data = &x;
        }
        ndspChnWaveBufAdd(v.ch[c], &w);
    }
    s.queued[b] = true;
    s.wrapped = p.wrapped;
    s.next_block = p.k + 1;
}

// The thread's: a file of g_files for path (open already, or opened now in
// the oldest slot no stream holds). -1 if it can't be opened.
int take_file(const char* path) {
    ++g_file_clock;
    for (int i = 0; i < kFiles; ++i) {
        if (g_files[i].open && std::strcmp(g_files[i].path, path) == 0) {
            g_files[i].used = g_file_clock;
            return i;
        }
    }
    int slot = -1;
    for (int i = 0; i < kFiles; ++i) {
        bool held = false;
        for (const Stream& st : g_stream) held = held || st.file == i;
        if (held) continue;
        if (slot < 0 || !g_files[i].open || (g_files[slot].open && g_files[i].used < g_files[slot].used)) slot = i;
        if (!g_files[i].open) break;
    }
    if (slot < 0) return -1;
    OpenFile& f = g_files[slot];
    if (f.open) fs::close_file(&f.file);
    f.open = false;
    const std::uint64_t t0 = platform::now_us();
    if (!fs::open_file(path, &f.file)) return -1;
    std::snprintf(f.path, sizeof f.path, "%s", path);
    f.open = true;
    f.used = g_file_clock;
    platform::log("audio: %s opened for streaming (%.0f ms, on the sound thread)", path, (platform::now_us() - t0) / 1000.0);
    return slot;
}

void stream_thread(void*) {
    while (!g_stop) {
        for (int si = 0; si < kStreams; ++si) {
            Stream& s = g_stream[si];
            LightLock_Lock(&g_lock);
            if (!s.active) {
                s.file = -1; // (stopped: its file stays open for the next)
                LightLock_Unlock(&g_lock);
                continue;
            }
            const unsigned serial = s.serial;
            if (s.want_open) {
                // Its file, outside the lock (a new one: a slow SD lookup).
                char path[sizeof s.path];
                std::memcpy(path, s.path, sizeof path);
                s.want_open = false;
                s.busy = true;
                LightLock_Unlock(&g_lock);
                const int f = take_file(path);
                LightLock_Lock(&g_lock);
                s.busy = false;
                if (s.active && s.serial == serial) {
                    s.file = f;
                    if (f < 0) s.ended = true;
                }
                LightLock_Unlock(&g_lock);
                if (f < 0) platform::log("audio: can't open %s", path);
                continue; // (its blocks next pass, 20 ms on)
            }
            int vi = -1;
            for (int i = 0; i < kVoices; ++i) {
                if (g_voice[i].used && g_voice[i].stream == si) vi = i;
            }
            if (vi < 0 || s.file < 0) {
                LightLock_Unlock(&g_lock);
                continue;
            }
            for (int b = 0; b < kStreamBuffers; ++b) {
                // A block the DSP has finished (both channels): the next one in it.
                if (s.queued[b] && s.wb[b][0].status != NDSP_WBUF_DONE) continue;
                if (s.queued[b] && s.clip.channels == 2 && s.wb[b][1].status != NDSP_WBUF_DONE) continue;
                s.queued[b] = false;
                Plan p;
                if (!plan_block(s, &p)) break;
                // The read outside the lock: the game's sound calls never
                // wait on the SD card. The buffer is out of the DSP's queue.
                fs::File* file = &g_files[s.file].file;
                const std::uint32_t bytes = p.len * static_cast<std::uint32_t>(s.clip.channels);
                std::uint8_t* buf = s.buf[b];
                s.busy = true;
                LightLock_Unlock(&g_lock);
                const bool ok = fs::read_at(file, p.file_at, buf, bytes);
                LightLock_Lock(&g_lock);
                s.busy = false;
                if (!s.active || s.serial != serial || !g_voice[vi].used || g_voice[vi].stream != si) break; // (stopped meanwhile)
                if (!ok) {
                    s.ended = true;
                    break;
                }
                queue_block(s, g_voice[vi], b, p);
            }
            LightLock_Unlock(&g_lock);
        }
        svcSleepThread(20 * 1000 * 1000LL); // 20 ms; a block lasts about 0.3 s
    }
}

int free_voice() {
    for (int i = 0; i < kVoices; ++i) {
        if (!g_voice[i].used) return i;
    }
    // Finished clips free their slot here.
    for (int i = 0; i < kVoices; ++i) {
        if (g_voice[i].stream < 0 && !playing_slot(i)) {
            release(g_voice[i]);
            return i;
        }
    }
    return -1;
}

} // namespace

bool init() {
    if (g_ready) return true;
    LightLock_Init(&g_lock);
    // The DSP firmware from the console's Home Menu when the SD card has none
    // (as DSP1 does, so no one needs to run it first).
    platform::dump_dsp_firmware_if_missing();
    const Result r = ndspInit();
    if (R_FAILED(r)) {
        platform::log("audio: no sound (ndspInit %08lx: no sdmc:/3ds/dspfirm.cdc, and it couldn't be dumped)", static_cast<unsigned long>(r));
        return false;
    }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetMasterVol(1.0f);
    for (Stream& s : g_stream) {
        for (int b = 0; b < kStreamBuffers; ++b) {
            s.buf[b] = static_cast<std::uint8_t*>(linearAlloc(kBlockBytes * 2));
        }
    }
    g_ready = true;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    g_stop = false;
    g_thread = threadCreate(stream_thread, nullptr, 16 * 1024, prio < 0x3F ? prio + 1 : 0x3F, -2, false);
    platform::log("audio: ready (ndsp)");
    return true;
}

void shutdown() {
    if (!g_ready) return;
    if (g_thread) {
        g_stop = true;
        threadJoin(g_thread, U64_MAX);
        threadFree(g_thread);
        g_thread = nullptr;
    }
    for (VoiceSlot& v : g_voice) {
        if (v.used) release(v);
    }
    for (OpenFile& f : g_files) {
        if (f.open) fs::close_file(&f.file);
        f.open = false;
    }
    for (Stream& s : g_stream) {
        s.file = -1;
        for (std::uint8_t*& b : s.buf) {
            linearFree(b);
            b = nullptr;
        }
    }
    ndspExit();
    g_ready = false;
}

bool available() { return g_ready; }

void* alloc(std::size_t bytes) { return linearAlloc(bytes); }
void free(void* p) {
    if (p) linearFree(p);
}

Voice play(const Clip& clip, const std::uint8_t* const data[2], float volume) {
    if (!g_ready || clip.channels < 1 || clip.channels > 2) return -1;
    LightLock_Lock(&g_lock);
    const int i = free_voice();
    VoiceSlot& v = g_voice[i < 0 ? 0 : i];
    if (i < 0 || !take_channels_reclaiming(clip.channels, v.ch)) {
        LightLock_Unlock(&g_lock);
        return -1;
    }
    v.used = true;
    v.serial = ++g_serial;
    v.gen = next_gen();
    v.channels = clip.channels;
    v.volume = volume;
    v.stream = -1;
    const std::uint32_t bytes = (clip.samples + kFrameSamples - 1) / kFrameSamples * kFrameBytes;
    for (int c = 0; c < clip.channels; ++c) {
        setup_channel(v.ch[c], clip, c);
        set_mix(v.ch[c], c, clip.channels, volume);
        DSP_FlushDataCache(data[c], bytes);
        ndspWaveBuf& w = v.wb[c];
        std::memset(&w, 0, sizeof w);
        w.data_adpcm = const_cast<std::uint8_t*>(data[c]);
        w.nsamples = clip.samples;
        v.ctx[c].index = clip.start[c].ps;
        v.ctx[c].history0 = clip.start[c].hist1;
        v.ctx[c].history1 = clip.start[c].hist2;
        w.adpcm_data = &v.ctx[c];
        w.looping = false;
        ndspChnWaveBufAdd(v.ch[c], &w);
    }
    LightLock_Unlock(&g_lock);
    return handle_of(i);
}

Voice play_stream(const Clip& clip, const char* path, std::uint32_t offset, float volume) {
    if (!g_ready || clip.channels < 1 || clip.channels > 2) return -1;
    LightLock_Lock(&g_lock);
    int si = -1;
    for (int k = 0; k < kStreams; ++k) {
        if (!g_stream[k].active && !g_stream[k].busy) si = k; // (not while the thread reads for its last start)
    }
    const int i = si < 0 ? -1 : free_voice();
    if (i < 0) {
        LightLock_Unlock(&g_lock);
        platform::log("audio: no stream free for %s", path);
        return -1;
    }
    Stream& s = g_stream[si];
    VoiceSlot& v = g_voice[i];
    if (!take_channels_for_stream(clip.channels, v.ch)) {
        int effects = 0, streams = 0;
        for (const VoiceSlot& o : g_voice) {
            if (o.used) ++(o.stream < 0 ? effects : streams);
        }
        platform::log("audio: no channels free for %s (%d effects, %d streams playing)", path, effects, streams);
        LightLock_Unlock(&g_lock);
        return -1;
    }
    v.used = true;
    v.gen = next_gen();
    v.channels = clip.channels;
    v.volume = volume;
    v.stream = si;
    s.active = true;
    std::snprintf(s.path, sizeof s.path, "%s", path);
    s.want_open = true; // (the thread opens it: the game never waits on the SD card)
    s.file = -1;
    ++s.serial;
    s.clip = clip;
    s.offset = offset;
    s.chan_bytes = (clip.samples + kFrameSamples - 1) / kFrameSamples * kFrameBytes;
    s.next_block = 0;
    s.ended = false;
    s.wrapped = false;
    for (bool& q : s.queued) q = false;
    for (int c = 0; c < clip.channels; ++c) {
        setup_channel(v.ch[c], clip, c);
        set_mix(v.ch[c], c, clip.channels, volume);
    }
    // The thread opens its file and reads its blocks (from its next pass,
    // within 20 ms; the file's first open on top), so the main thread never
    // waits for the SD card.
    LightLock_Unlock(&g_lock);
    return handle_of(i);
}

void set_volume(Voice h, float volume) {
    const int i = g_ready ? slot_of(h) : -1;
    if (i < 0) return;
    VoiceSlot& v = g_voice[i];
    v.volume = volume;
    for (int c = 0; c < v.channels; ++c) set_mix(v.ch[c], c, v.channels, volume);
}

void set_paused(Voice h, bool paused) {
    const int i = g_ready ? slot_of(h) : -1;
    if (i < 0) return;
    const VoiceSlot& v = g_voice[i];
    for (int c = 0; c < v.channels; ++c) ndspChnSetPaused(v.ch[c], paused);
}

void stop(Voice h) {
    if (!g_ready) return;
    LightLock_Lock(&g_lock);
    const int i = slot_of(h);
    if (i >= 0) release(g_voice[i]);
    LightLock_Unlock(&g_lock);
}

bool playing(Voice h) {
    const int i = g_ready ? slot_of(h) : -1;
    return i >= 0 && playing_slot(i);
}

namespace {
bool playing_slot(int i) {
    if (!g_ready || i < 0 || i >= kVoices || !g_voice[i].used) return false;
    const VoiceSlot& v = g_voice[i];
    if (v.stream >= 0) {
        const Stream& s = g_stream[v.stream];
        if (!s.ended) return true;
        for (int b = 0; b < kStreamBuffers; ++b) {
            if (s.queued[b] && s.wb[b][0].status != NDSP_WBUF_DONE) return true;
        }
        return false;
    }
    const u8 st = v.wb[0].status;
    return st == NDSP_WBUF_QUEUED || st == NDSP_WBUF_PLAYING;
}
} // namespace

} // namespace nectar::audio
