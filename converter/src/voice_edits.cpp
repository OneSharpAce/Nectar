#include "nectar/converter/voice_edits.h"

#include <algorithm>
#include <cmath>

// The recipes: every join blended over 8 ms;
// a piece put in "matched" to the loudness of what it stands for (RMS over
// its samples above 0.02); "slower" stretches a hiss (an "ss": no pitch)
// by windowed overlap-add.

namespace nectar::converter {
namespace {

constexpr int kRate = 44100;

using Pcm = std::vector<float>;

std::size_t at(double t) { return static_cast<std::size_t>(t * kRate); } // (as the takes: truncated)

Pcm piece(const Pcm& x, double t0, double t1) {
    const std::size_t a = std::min(at(t0), x.size()), b = std::min(at(t1), x.size());
    return b > a ? Pcm(x.begin() + static_cast<std::ptrdiff_t>(a), x.begin() + static_cast<std::ptrdiff_t>(b)) : Pcm{};
}

Pcm from(const Pcm& x, double t0) { return piece(x, t0, static_cast<double>(x.size()) / kRate + 1); }

Pcm quiet(double t) { return Pcm(at(t), 0.0f); }

double rms(const Pcm& x) {
    double sum = 0;
    std::size_t n = 0;
    for (float v : x) {
        if (std::fabs(v) > 0.02f) {
            sum += static_cast<double>(v) * v;
            ++n;
        }
    }
    return n ? std::sqrt(sum / static_cast<double>(n)) : 0.0;
}

Pcm matched(Pcm x, const Pcm& like) {
    const double a = rms(x), b = rms(like);
    if (a > 0 && b > 0) {
        const float g = static_cast<float>(b / a);
        for (float& v : x) v *= g;
    }
    return x;
}

Pcm join(const std::vector<Pcm>& parts) {
    const std::size_t fade = at(0.008);
    Pcm out = parts.empty() ? Pcm{} : parts[0];
    for (std::size_t k = 1; k < parts.size(); ++k) {
        const Pcm& p = parts[k];
        const std::size_t n = std::min({fade, out.size(), p.size()});
        const std::size_t base = out.size() - n;
        for (std::size_t i = 0; i < n; ++i) {
            const float r = n > 1 ? static_cast<float>(i) / static_cast<float>(n - 1) : 1.0f;
            out[base + i] = out[base + i] * (1 - r) + p[i] * r;
        }
        out.insert(out.end(), p.begin() + static_cast<std::ptrdiff_t>(n), p.end());
    }
    return out;
}

// A hiss played over factor times as long: Hann windows (1024) read every
// 256 / factor samples, laid every 256, the sum evened by the windows'.
Pcm slower(const Pcm& x, double factor) {
    const std::size_t n_out = static_cast<std::size_t>(static_cast<double>(x.size()) * factor);
    constexpr std::size_t kWin = 1024, kHop = 256;
    Pcm y(n_out + kWin, 0.0f), norm(n_out + kWin, 0.0f);
    std::vector<float> w(kWin);
    for (std::size_t i = 0; i < kWin; ++i) w[i] = 0.5f - 0.5f * std::cos(2.0f * 3.14159265f * static_cast<float>(i) / kWin);
    for (std::size_t o = 0; o < n_out + kWin; o += kHop) {
        const double src = (static_cast<double>(o) - kWin / 2.0) / factor + kWin / 2.0;
        for (std::size_t i = 0; i < kWin && o + i < y.size(); ++i) {
            const long long s = static_cast<long long>(src) - static_cast<long long>(kWin / 2) + static_cast<long long>(i);
            const float v = s >= 0 && s < static_cast<long long>(x.size()) ? x[static_cast<std::size_t>(s)] : 0.0f;
            y[o + i] += v * w[i];
            norm[o + i] += w[i];
        }
    }
    Pcm out(n_out);
    for (std::size_t i = 0; i < n_out; ++i) {
        const std::size_t k = i + kWin / 2;
        out[i] = norm[k] > 1e-3f ? y[k] / norm[k] : 0.0f;
    }
    return out;
}

const char* const kLine8 = "kyu_openingscene_part4_8"; // the HunieBee line (right-click)
const char* const kLine9 = "kyu_openingscene_part4_9"; // the tab line (the top of the screen)
const char* const kDress = "kyu_question_3";            // her question about her dress (its "dress")
const char* const kExtra = "kyu_openingscene_part3_18"; // the extra move line (its "extra")
const char* const kSex = "kyu_introscene_6";             // the intro's "sex machine"
const char* const kBottom = "kyu_openingscene_part3_12"; // the Sexuality tokens line (its "bottom")

// "right-click" (2.80-3.40, its "at" too: it starts with the click's k) out;
// 0.10 s of quiet (the p's closure); "press": the p of "pretty" (this line,
// 3.418-3.445), "re" of "dress" (2.000-2.140) and its "ss" (2.140-2.215)
// slowed to 0.085 s; 0.09 s; "X": the "e" of "extra" (3.035-3.165) and the
// "ks" of "sex" ("sex machine", 4.150-4.280); 0.12 s; "at" from line 9's
// "button at the" (2.445-2.55: after the n of "button", before "the"); the
// line again from 3.40.
Pcm line8(const Pcm& l8, const Pcm& dress, const Pcm& extra, const Pcm& sex, const Pcm& l9) {
    const Pcm replaced = piece(l8, 2.80, 3.265);
    const Pcm press = matched(join({piece(l8, 3.418, 3.445), piece(dress, 2.000, 2.140), slower(piece(dress, 2.140, 2.215), 0.085 / 0.075)}),
                              replaced);
    const Pcm x = matched(join({piece(extra, 3.035, 3.165), piece(sex, 4.150, 4.280)}), replaced);
    const Pcm at_ = matched(piece(l9, 2.445, 2.55), piece(l8, 3.265, 3.40));
    return join({piece(l8, 0, 2.80), quiet(0.10), press, quiet(0.09), x, quiet(0.12), at_, from(l8, 3.40)});
}

// "top" (2.67-2.885) out; "bottom" ("the bottom right", 3.64-3.99) in, as
// loud as the "top" it replaces.
Pcm line9(const Pcm& l9, const Pcm& bottom) {
    const Pcm b = matched(piece(bottom, 3.64, 3.99), piece(l9, 2.67, 2.885));
    return join({piece(l9, 0, 2.67), b, from(l9, 2.885)});
}

} // namespace

const std::vector<std::string>& voice_edit_sources() {
    static const std::vector<std::string> kSources = {kLine8, kLine9, kDress, kExtra, kSex, kBottom};
    return kSources;
}

bool is_edited_voice(const std::string& clip) { return clip == kLine8 || clip == kLine9; }

bool edit_voice(const std::string& clip, const std::map<std::string, MonoPcm>& sources, std::vector<std::int16_t>* out,
                std::string* why) {
    auto get = [&](const char* name) -> const Pcm* {
        const auto it = sources.find(name);
        if (it == sources.end()) {
            *why = std::string("no ") + name + " in the game";
            return nullptr;
        }
        if (it->second.rate != kRate) {
            *why = std::string(name) + " isn't 44.1 kHz";
            return nullptr;
        }
        return &it->second.samples;
    };
    Pcm edited;
    if (clip == kLine8) {
        const Pcm *l8 = get(kLine8), *dress = get(kDress), *extra = get(kExtra), *sex = get(kSex), *l9 = get(kLine9);
        if (!l8 || !dress || !extra || !sex || !l9) return false;
        edited = line8(*l8, *dress, *extra, *sex, *l9);
    } else if (clip == kLine9) {
        const Pcm *l9 = get(kLine9), *bottom = get(kBottom);
        if (!l9 || !bottom) return false;
        edited = line9(*l9, *bottom);
    } else {
        *why = "not an edited line";
        return false;
    }
    out->resize(edited.size());
    for (std::size_t i = 0; i < edited.size(); ++i) {
        const float v = std::clamp(edited[i], -1.0f, 1.0f);
        (*out)[i] = static_cast<std::int16_t>(v * 32767); // (as the takes: truncated)
    }
    return true;
}

double voice_edit_length_change(const std::string& clip) {
    // The recipe's own arithmetic: its length less the PC's take's, whatever
    // that is (silence of a long enough length stands in for each clip).
    if (!is_edited_voice(clip)) return 0;
    std::map<std::string, MonoPcm> blank;
    constexpr double kLong = 10.0;
    for (const std::string& s : voice_edit_sources()) blank[s] = MonoPcm{kRate, Pcm(at(kLong), 0.0f)};
    std::vector<std::int16_t> out;
    std::string why;
    if (!edit_voice(clip, blank, &out, &why)) return 0;
    return static_cast<double>(out.size()) / kRate - kLong;
}

} // namespace nectar::converter
