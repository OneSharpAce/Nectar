#include "nectar/converter/game_text.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "nectar/formats/game_tables.h"
#include "nectar/formats/game_text.h"

namespace nectar::converter {
namespace {

std::uint32_t u32(const std::vector<unsigned char>& d, std::size_t at) {
    return d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
}
std::uint16_t u16(const std::vector<unsigned char>& d, std::size_t at) {
    return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

// UTF-16LE to UTF-8 (pairs joined; a lone half becomes U+FFFD).
std::string utf8(const unsigned char* p, std::size_t units) {
    std::string out;
    for (std::size_t i = 0; i < units; ++i) {
        std::uint32_t c = p[2 * i] | (p[2 * i + 1] << 8);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units) {
            const std::uint32_t lo = p[2 * i + 2] | (p[2 * i + 3] << 8);
            if (lo >= 0xDC00 && lo < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            } else {
                c = 0xFFFD;
            }
        } else if (c >= 0xD800 && c < 0xE000) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// The assembly's user strings (ECMA-335 II.24.2.4, the #US heap), as UTF-8.
bool user_strings(const std::vector<unsigned char>& d, std::vector<std::string>* out, std::string* error) {
    auto bad = [&](const char* what) {
        *error = std::string("Assembly-CSharp.dll: ") + what;
        return false;
    };
    if (d.size() < 0x40) return bad("too short");
    const std::size_t pe = u32(d, 0x3C);
    if (pe + 24 > d.size() || u32(d, pe) != 0x00004550u) return bad("not a PE file");
    const std::uint16_t sections = u16(d, pe + 6), opt_size = u16(d, pe + 20);
    const std::size_t opt = pe + 24;
    if (opt + opt_size > d.size()) return bad("bad headers");
    const std::size_t dirs = opt + (u16(d, opt) == 0x10B ? 96 : 112);
    if (dirs + 15 * 8 > d.size()) return bad("no CLI header");
    const std::uint32_t cli_rva = u32(d, dirs + 14 * 8);
    struct Section { std::uint32_t va, size, raw; };
    std::vector<Section> secs;
    for (std::uint16_t i = 0; i < sections; ++i) {
        const std::size_t s = opt + opt_size + i * 40u;
        if (s + 40 > d.size()) return bad("bad section table");
        const std::uint32_t vsize = u32(d, s + 8), raw_size = u32(d, s + 16);
        secs.push_back({u32(d, s + 12), vsize > raw_size ? vsize : raw_size, u32(d, s + 20)});
    }
    auto offset = [&](std::uint32_t rva, std::size_t* at) {
        for (const Section& s : secs) {
            if (rva >= s.va && rva < s.va + s.size) {
                *at = rva - s.va + s.raw;
                return *at < d.size();
            }
        }
        return false;
    };
    std::size_t cli = 0, md = 0;
    if (!cli_rva || !offset(cli_rva, &cli) || cli + 16 > d.size()) return bad("no CLI header");
    if (!offset(u32(d, cli + 8), &md) || md + 16 > d.size() || u32(d, md) != 0x424A5342u) return bad("no metadata");
    std::size_t p = md + 16 + u32(d, md + 12) + 2;
    if (p + 2 > d.size()) return bad("bad metadata");
    const std::uint16_t streams = u16(d, p);
    p += 2;
    std::size_t us = 0, us_size = 0;
    for (std::uint16_t i = 0; i < streams; ++i) {
        if (p + 8 > d.size()) return bad("bad stream headers");
        const std::uint32_t at = u32(d, p), size = u32(d, p + 4);
        p += 8;
        std::string name;
        while (p < d.size() && d[p]) name += static_cast<char>(d[p++]);
        p = (p + 4) & ~static_cast<std::size_t>(3);
        if (name == "#US") {
            us = md + at;
            us_size = size;
        }
    }
    if (!us || us + us_size > d.size()) return bad("no user strings");
    for (std::size_t i = 1; i < us_size;) {
        const unsigned char b = d[us + i];
        std::size_t len = 0, head = 1;
        if ((b & 0x80) == 0) {
            len = b;
        } else if ((b & 0xC0) == 0x80) {
            if (i + 1 >= us_size) break;
            len = ((b & 0x3Fu) << 8) | d[us + i + 1];
            head = 2;
        } else {
            if (i + 3 >= us_size) break;
            len = ((b & 0x1Fu) << 24) | (d[us + i + 1] << 16) | (d[us + i + 2] << 8) | d[us + i + 3];
            head = 4;
        }
        i += head;
        if (i + len > us_size) break;
        if (len > 1) out->push_back(utf8(&d[us + i], (len - 1) / 2)); // (its last byte is a flag)
        i += len;
    }
    return true;
}

// "[[text]tag]": text.
std::string inner_text(const std::string& s) {
    if (s.size() < 4 || s.compare(0, 2, "[[") != 0) return s;
    const std::size_t end = s.find(']', 2);
    return end == std::string::npos ? s : s.substr(2, end - 2);
}

// A table's values as the assembly stores them: 4-byte little-endian numbers.
std::uint32_t table_hash(const std::vector<std::uint32_t>& v) {
    std::vector<char> b;
    for (std::uint32_t x : v) {
        for (int k = 0; k < 4; ++k) b.push_back(static_cast<char>((x >> (8 * k)) & 0xFF));
    }
    return formats::fnv1a(b.data(), b.size());
}

// Every array the assembly's code fills one element at a time (the compiler
// does that for one with mostly zeros): "count newarr", then "dup index value
// stelem" for each element it sets (ECMA-335 III). And every list it fills
// with a collection initializer: "load value callvirt Add" again and again,
// the same load (dup or ldloc) and the same Add each time. Another array's
// values are a block of data (InitializeArray), found by scanning (below).
void il_arrays(const std::vector<unsigned char>& d, std::vector<std::vector<std::uint32_t>>* out) {
    auto small_int = [&](std::size_t at, int* v, std::size_t* len) { // ldc.i4.0-8, ldc.i4.s, ldc.i4
        if (at >= d.size()) return false;
        const unsigned char op = d[at];
        if (op >= 0x16 && op <= 0x1E) {
            *v = op - 0x16;
            *len = 1;
        } else if (op == 0x15) {
            *v = -1;
            *len = 1;
        } else if (op == 0x1F && at + 1 < d.size()) {
            *v = static_cast<signed char>(d[at + 1]);
            *len = 2;
        } else if (op == 0x20 && at + 4 < d.size()) {
            *v = static_cast<int>(u32(d, at + 1));
            *len = 5;
        } else {
            return false;
        }
        return true;
    };
    for (std::size_t at = 0; at + 6 < d.size(); ++at) {
        int count = 0;
        std::size_t len = 0;
        if (!small_int(at, &count, &len) || count < 1 || count > 256) continue;
        std::size_t p = at + len;
        if (p + 5 > d.size() || d[p] != 0x8D) continue; // newarr
        p += 5;
        std::vector<std::uint32_t> v(static_cast<std::size_t>(count), 0);
        int set = 0;
        while (p + 1 < d.size() && d[p] == 0x25) { // dup
            int index = 0;
            if (!small_int(p + 1, &index, &len) || index < 0 || index >= count) break;
            std::size_t q = p + 1 + len;
            std::uint32_t value = 0;
            if (q + 5 < d.size() && d[q] == 0x22 && d[q + 5] == 0xA0) { // ldc.r4 stelem.r4
                value = u32(d, q + 1);
                q += 6;
            } else {
                int iv = 0;
                if (!small_int(q, &iv, &len) || q + len >= d.size() || d[q + len] != 0x9E) break; // stelem.i4
                value = static_cast<std::uint32_t>(iv);
                q += len + 1;
            }
            v[static_cast<std::size_t>(index)] = value;
            ++set;
            p = q;
        }
        if (set > 0) out->push_back(std::move(v));
    }
    for (std::size_t at = 0; at + 8 < d.size();) {
        std::vector<std::uint32_t> v;
        std::size_t p = at, load_len = 0;
        const unsigned char* load = nullptr;
        const unsigned char* add = nullptr;
        while (p + 8 < d.size()) {
            const unsigned char op = d[p];
            const std::size_t n = op == 0x11 ? 2 : 1; // ldloc.s, or dup / ldloc.0-3
            if (!(op == 0x25 || (op >= 0x06 && op <= 0x09) || op == 0x11)) break;
            if (load && (n != load_len || std::memcmp(load, &d[p], n) != 0)) break;
            int value = 0;
            std::size_t len = 0;
            if (!small_int(p + n, &value, &len)) break;
            const std::size_t q = p + n + len;
            if (q + 5 > d.size() || d[q] != 0x6F) break; // callvirt
            if (add && std::memcmp(add, &d[q + 1], 4) != 0) break;
            load = &d[p];
            load_len = n;
            add = &d[q + 1];
            v.push_back(static_cast<std::uint32_t>(value));
            p = q + 5;
        }
        if (v.size() >= 2) {
            out->push_back(std::move(v));
            at = p;
        } else {
            ++at;
        }
    }
}

// content/tables.txt: "<name> <value> <value> ..." a line.
bool write_game_tables(const std::vector<unsigned char>& d, const std::string& out_dir, std::string* report,
                       std::string* error) {
    std::vector<std::vector<std::uint32_t>> built;
    il_arrays(d, &built);
    std::string text = "# The puzzle's number tables from the game's Assembly-CSharp.dll (formats/game_tables.h).\n";
    int found = 0;
    for (const formats::GameTableEntry& e : formats::kGameTables) {
        const std::size_t size = e.count * 4u;
        std::vector<std::uint32_t> values;
        // A block of data, 4-byte aligned in the file.
        for (std::size_t at = 0; values.empty() && at + size <= d.size(); at += 4) {
            if (formats::fnv1a(reinterpret_cast<const char*>(&d[at]), size) != e.hash) continue;
            for (std::size_t i = 0; i < e.count; ++i) values.push_back(u32(d, at + 4 * i));
        }
        // Or an array the code fills.
        for (const std::vector<std::uint32_t>& v : built) {
            if (!values.empty()) break;
            if (v.size() == e.count && table_hash(v) == e.hash) values = v;
        }
        if (values.empty()) {
            *report += std::string("tables: ") + e.name + " not found in Assembly-CSharp.dll\n";
            continue;
        }
        text += e.name;
        for (std::uint32_t x : values) {
            char num[32];
            if (e.is_float) {
                float f = 0;
                std::memcpy(&f, &x, 4);
                std::snprintf(num, sizeof num, " %.9g", static_cast<double>(f)); // (reads back exactly)
            } else {
                std::snprintf(num, sizeof num, " %d", static_cast<int>(x));
            }
            text += num;
        }
        text += "\n";
        ++found;
    }
    const std::string out_path = out_dir + "/tables.txt";
    std::FILE* f = std::fopen(out_path.c_str(), "wb");
    if (!f || std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
        if (f) std::fclose(f);
        *error = "can't write " + out_path;
        return false;
    }
    std::fclose(f);
    *report += "tables: " + std::to_string(found) + " of " +
               std::to_string(sizeof formats::kGameTables / sizeof formats::kGameTables[0]) + " tables\n";
    return true;
}

}  // namespace

bool write_game_text(const std::string& data_dir, const std::string& out_dir, std::string* report, std::string* error) {
    std::string dir = data_dir;
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    const std::string path = dir + "Managed/Assembly-CSharp.dll";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        *error = "can't read " + path;
        return false;
    }
    const std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::string> strings;
    if (!user_strings(data, &strings, error)) return false;

    std::string text = "# The game's interface lines from its Assembly-CSharp.dll (formats/game_text.h).\n";
    int found = 0;
    for (const formats::GameTextEntry& e : formats::kGameTexts) {
        const std::string* match = nullptr;
        for (const std::string& s : strings) {
            if (s.size() == e.length && formats::fnv1a(s.data(), s.size()) == e.hash) {
                match = &s;
                break;
            }
        }
        if (!match) {
            *report += std::string("strings: ") + e.name + " not found in Assembly-CSharp.dll\n";
            continue;
        }
        text += std::string(e.name) + " " + (e.inner ? inner_text(*match) : *match) + "\n";
        ++found;
    }
    const std::string out_path = out_dir + "/strings.txt";
    std::FILE* f = std::fopen(out_path.c_str(), "wb");
    if (!f || std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
        if (f) std::fclose(f);
        *error = "can't write " + out_path;
        return false;
    }
    std::fclose(f);
    *report += "strings: " + std::to_string(found) + " of " +
               std::to_string(sizeof formats::kGameTexts / sizeof formats::kGameTexts[0]) + " lines\n";
    return write_game_tables(data, out_dir, report, error);
}

}  // namespace nectar::converter
