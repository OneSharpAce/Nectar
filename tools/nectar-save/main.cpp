// nectar-save: looks at the PC game's save files (and the Kickstarter bonus
// file), through the same reader/writer the 3DS uses.
//
//   nectar-save dump  <file> [depth]   outline of the object graph
//   nectar-save check <file>...        read, write back, compare: the bytes
//                                      must come back the same
//   nectar-save slots <file>           what each slot's card shows, and the
//                                      settings kept in the save
//   nectar-save photos <file>          per started slot: each girl's earned
//                                      photos (by girl id) and the messages
//                                      received (the gallery's data)
//   nectar-save traits <file>          per started slot: the trait levels
//   nectar-save records <file>         every record of the file, raw
//   nectar-save new <out>              a new save, as the game makes one
//   nectar-save erase-test <file> <slot 1-4> <out>
//                                      erases the slot in memory and writes
//                                      the result to <out> (never over <file>),
//                                      then reads <out> back
//   nectar-save session-test <file> <slot 1-4> <out>
//   nectar-save set | give | panties <file> <slot 1-4> <out> ...
//                                      test edits of a slot, written to <out>
//                                      (never over <file>), then read back
//
// The PC game's saves (%USERPROFILE%\AppData\LocalLow\HuniePot\HuniePop\) are only
// read; the commands that write take an <out> path.

#include "nectar/save/nrbf.h"
#include "nectar/save/save_game.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace nrbf = nectar::save::nrbf;

namespace {

bool read_file(const char* path, std::vector<std::uint8_t>* out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::uint8_t buf[65536];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

int usage() {
    std::fprintf(stderr, "usage: nectar-save dump <file> [depth] | check <file>... | slots <file> |\n"
                         "                   photos <file> | traits <file> | records <file> | new <out> |\n"
                         "                   erase-test <file> <slot 1-4> <out> | session-test <file> <slot 1-4> <out> |\n"
                         "                   give <file> <slot 1-4> <out> <item id>... (into the inventory's empty slots) |\n"
                         "                   panties <file> <slot 1-4> <out> <girl id>... (gotPanties, for the secret girls) |\n"
                         "                   set <file> <slot 1-4> <out> slot.<field>=<n|true|false> girl.<id>.<field>=<n|true|false>...\n");
    return 2;
}

bool load_save(const char* path, nectar::save::SaveGame* game) {
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!read_file(path, &bytes)) {
        std::fprintf(stderr, "can't read %s\n", path);
        return false;
    }
    if (!game->load(bytes.data(), bytes.size(), &error)) {
        std::fprintf(stderr, "%s: %s\n", path, error.c_str());
        return false;
    }
    return true;
}

void print_slots(const nectar::save::SaveGame& game) {
    namespace sv = nectar::save;
    const sv::SavedSettings st = game.settings();
    std::printf("settings: music %d sound %d voice %d, voice mode %d, particle limit %d, %s\n", st.music_volume,
                st.sound_volume, st.voice_volume, st.voice, st.limit, st.censored ? "censored" : "uncensored");
    for (int i = 0; i < game.slot_count(); ++i) {
        const sv::SlotSummary s = game.slot(i);
        if (!s.started) {
            std::printf("Slot %d: no data\n", i + 1);
            continue;
        }
        std::printf("Slot %d: %s, %s %s, girl %d at location %d, money %d, hunie %d, %d%%\n", i + 1,
                    s.gender ? "female" : "male", sv::date_text(s.minutes).c_str(),
                    sv::daytime_text(sv::daytime(s.minutes)), s.girl, s.location, s.money, s.hunie, s.percent);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string cmd = argv[1];
    if (cmd == "new") {
        // A new save as the game makes one with none on the SD card (SaveGame::create).
        nectar::save::SaveGame game;
        game.create();
        std::vector<std::uint8_t> bytes;
        game.write(&bytes);
        FILE* f = std::fopen(argv[2], "wb");
        if (!f || std::fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size()) return 1;
        std::fclose(f);
        std::printf("%s: %zu bytes, %d slots\n", argv[2], bytes.size(), game.slot_count());
        return game.loaded() ? 0 : 1;
    }
    if (cmd == "records") {
        std::vector<std::uint8_t> bytes;
        nrbf::Document doc;
        std::string error;
        if (!read_file(argv[2], &bytes) || !nrbf::read(bytes.data(), bytes.size(), &doc, &error)) {
            std::fprintf(stderr, "%s: %s\n", argv[2], error.c_str());
            return 1;
        }
        std::printf("header %d major %d minor %d root %d\n", doc.header_id, doc.major, doc.minor, doc.root);
        for (const auto& l : doc.libraries) std::printf("library %d %s\n", l.id, l.name.c_str());
        for (std::size_t c = 0; c < doc.classes.size(); ++c) {
            const auto& d = doc.classes[c];
            std::printf("class %zu %s lib %d types %d\n", c, d.name.c_str(), d.library, d.has_types ? 1 : 0);
            for (std::size_t m = 0; m < d.members.size(); ++m) {
                const auto& t = m < d.types.size() ? d.types[m] : nrbf::TypeInfo{};
                std::printf("   %s : bin %d prim %d class '%s' lib %d\n", d.members[m].c_str(), static_cast<int>(t.type),
                            static_cast<int>(t.prim), t.class_name.c_str(), t.library);
            }
        }
        for (std::size_t o = 0; o < doc.objects.size(); ++o) {
            const auto& ob = doc.objects[o];
            std::printf("obj %zu id %d kind %d inline %d", o, o < doc.ids.size() ? doc.ids[o] : 0, static_cast<int>(ob.kind),
                        ob.inline_ ? 1 : 0);
            if (ob.kind == nrbf::Object::Kind::Class) std::printf(" class %d", ob.class_def);
            if (ob.kind == nrbf::Object::Kind::String) std::printf(" text '%s'", ob.text.c_str());
            if (ob.kind == nrbf::Object::Kind::Array) {
                std::printf(" array rec %d bat %d len", ob.array_record, ob.binary_array_type);
                for (int l : ob.lengths) std::printf(" %d", l);
                std::printf(" elem bin %d prim %d '%s' lib %d", static_cast<int>(ob.element.type), static_cast<int>(ob.element.prim),
                            ob.element.class_name.c_str(), ob.element.library);
            }
            std::printf(" vals");
            for (const auto& v : ob.values) {
                if (v.kind == nrbf::Value::Kind::Null) std::printf(" null");
                else if (v.kind == nrbf::Value::Kind::Object) std::printf(" #%d", v.object);
                else std::printf(" p%d:%lld", static_cast<int>(v.prim), static_cast<long long>(v.i));
            }
            std::printf("\n");
        }
        std::printf("top");
        for (int t : doc.top_order) std::printf(" %d", t);
        std::printf("\n");
        return 0;
    }
    if (cmd == "dump") {
        std::vector<std::uint8_t> bytes;
        if (!read_file(argv[2], &bytes)) {
            std::fprintf(stderr, "can't read %s\n", argv[2]);
            return 1;
        }
        nrbf::Document doc;
        std::string error;
        if (!nrbf::read(bytes.data(), bytes.size(), &doc, &error)) {
            std::fprintf(stderr, "%s: %s\n", argv[2], error.c_str());
            return 1;
        }
        std::fputs(nrbf::dump(doc, argc > 3 ? std::atoi(argv[3]) : 6).c_str(), stdout);
        return 0;
    }
    if (cmd == "check") {
        int failed = 0;
        for (int a = 2; a < argc; ++a) {
            std::vector<std::uint8_t> bytes, again;
            nrbf::Document doc;
            std::string error;
            if (!read_file(argv[a], &bytes)) {
                std::printf("%s: can't read\n", argv[a]);
                ++failed;
                continue;
            }
            if (!nrbf::read(bytes.data(), bytes.size(), &doc, &error)) {
                std::printf("%s: %s\n", argv[a], error.c_str());
                ++failed;
                continue;
            }
            nrbf::write(doc, &again);
            std::size_t diff = 0;
            while (diff < bytes.size() && diff < again.size() && bytes[diff] == again[diff]) ++diff;
            if (bytes == again) {
                std::printf("%s: %zu objects, %zu bytes: written back identical\n", argv[a], doc.objects.size(), bytes.size());
            } else {
                std::printf("%s: written back differs at byte %zu (%zu vs %zu bytes)\n", argv[a], diff, bytes.size(),
                            again.size());
                ++failed;
            }
        }
        return failed ? 1 : 0;
    }
    if (cmd == "slots") {
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        print_slots(game);
        return 0;
    }
    if (cmd == "photos") {
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        for (int s = 0; s < game.slot_count(); ++s) {
            if (!game.slot(s).started) continue;
            std::printf("slot %d:\n  photos earned (girl id: photo indexes):", s + 1);
            for (int girl = 0; girl < 16; ++girl) {
                const std::vector<int> p = game.photos_earned(s, girl);
                if (p.empty()) continue;
                std::printf(" %d:", girl);
                for (std::size_t i = 0; i < p.size(); ++i) std::printf("%s%d", i ? "," : "", p[i]);
            }
            std::printf("\n  messages:");
            for (int m : game.messages(s)) std::printf(" %d", m);
            std::printf("\n");
        }
        return 0;
    }
    if (cmd == "traits") {
        // Each started slot's trait levels.
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        for (int s = 0; s < game.slot_count(); ++s) {
            if (!game.slot(s).started) continue;
            int levels[nectar::save::SaveGame::kTraits];
            game.trait_levels(s, levels);
            std::printf("slot %d: traits", s + 1);
            for (int v : levels) std::printf(" %d", v);
            std::printf("\n");
        }
        return 0;
    }
    if (cmd == "session-test" && argc == 5) {
        // A session's changes as LocationScreen::commit_session makes them,
        // into a copy: munie, hunie, minutes, trait levels,
        // the inventory and gifts, a Store list, a girl's stats, details,
        // lists, style and the texts' read flags. tools/savecheck then loads
        // it with the PC's classes.
        if (std::string(argv[2]) == argv[4]) {
            std::fprintf(stderr, "<out> must not be the save itself\n");
            return 2;
        }
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        const int s = std::atoi(argv[3]) - 1;
        if (s < 0 || s >= game.slot_count() || !game.slot(s).started) {
            std::fprintf(stderr, "slot %d isn't a started game\n", s + 1);
            return 1;
        }
        game.set_slot_int(s, "money", 12345);
        game.set_slot_int(s, "hunie", 6789);
        game.set_slot_int(s, "totalMinutesElapsed", game.slot(s).minutes + 360);
        int levels[nectar::save::SaveGame::kTraits];
        game.trait_levels(s, levels);
        for (int t = 0; t < nectar::save::SaveGame::kTraits; ++t) {
            game.set_trait_level(s, t, levels[t] < 6 ? levels[t] + 1 : levels[t]);
        }
        std::vector<nectar::save::SaveGame::ItemEntry> inv = game.item_list(s, "inventory");
        if (inv.size() >= 2) std::swap(inv[0], inv[1]);
        game.set_item_list(s, "inventory", inv);
        std::vector<nectar::save::SaveGame::ItemEntry> gifts = game.item_list(s, "gifts");
        if (!gifts.empty()) gifts[0] = {0, 0};
        game.set_item_list(s, "gifts", gifts);
        std::vector<nectar::save::SaveGame::StoreEntry> store = game.store_list(s, "storeGifts");
        if (!store.empty()) store[0].sold_out = true;
        game.set_store_list(s, "storeGifts", store);
        for (int girl = 1; girl <= 12; ++girl) {
            nectar::save::SaveGame::GirlState st;
            if (!game.girl_state(s, girl, &st) || st.met_status != 3) continue;
            game.set_girl_int(s, girl, "appetite", 3);
            game.set_girl_int(s, girl, "inebriation", 4);
            game.set_girl_details(s, girl, st.details | 1u);
            game.set_girl_list(s, girl, "recentQuizzes", {1, 2});
            game.set_girl_int(s, girl, "hairstyle", 0);
            std::printf("girl %d edited\n", girl);
            break;
        }
        std::vector<nectar::save::SaveGame::MessageEntry> texts = game.message_list(s);
        for (auto& m : texts) m.viewed = true;
        if (!game.set_messages(s, texts)) std::printf("(texts not rewritten)\n");
        std::vector<std::uint8_t> out;
        game.write(&out);
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        if (!ok) return 1;
        nectar::save::SaveGame again;
        if (!load_save(argv[4], &again)) return 1;
        again.trait_levels(s, levels);
        std::printf("wrote %s (%zu bytes); slot %d reads back money %d, traits", argv[4], out.size(), s + 1, again.slot(s).money);
        for (int v : levels) std::printf(" %d", v);
        std::printf("\n");
        return 0;
    }
    if (cmd == "erase-test" && argc == 5) {
        if (std::string(argv[2]) == argv[4]) {
            std::fprintf(stderr, "<out> must not be the save itself\n");
            return 2;
        }
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        const int slot = std::atoi(argv[3]) - 1;
        if (!game.erase(slot)) {
            std::fprintf(stderr, "can't erase slot %d (no unused slot to copy from?)\n", slot + 1);
            return 1;
        }
        std::vector<std::uint8_t> out;
        game.write(&out);
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        if (!ok) return 1;
        nectar::save::SaveGame again;
        if (!load_save(argv[4], &again)) return 1;
        std::printf("wrote %s (%zu bytes); read back:\n", argv[4], out.size());
        print_slots(again);
        return 0;
    }
    if (cmd == "set" && argc >= 6) {
        // A slot's or a girl's fields, by their save names, set for testing:
        // ints, or bools as true / false.
        if (std::string(argv[2]) == argv[4]) {
            std::fprintf(stderr, "<out> must not be the save itself\n");
            return 2;
        }
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        const int slot = std::atoi(argv[3]) - 1;
        for (int a = 5; a < argc; ++a) {
            std::string spec = argv[a];
            const std::size_t eq = spec.find('=');
            if (eq == std::string::npos) {
                std::fprintf(stderr, "%s: expected <path>=<value>\n", argv[a]);
                return 2;
            }
            const std::string value = spec.substr(eq + 1), path = spec.substr(0, eq);
            const bool is_bool = value == "true" || value == "false";
            if (path.rfind("slot.", 0) == 0) {
                const std::string field = path.substr(5);
                if (is_bool) game.set_slot_bool(slot, field.c_str(), value == "true");
                else game.set_slot_int(slot, field.c_str(), std::atoi(value.c_str()));
            } else if (path.rfind("girl.", 0) == 0) {
                const std::size_t dot = path.find('.', 5);
                if (dot == std::string::npos) {
                    std::fprintf(stderr, "%s: expected girl.<id>.<field>\n", argv[a]);
                    return 2;
                }
                const int girl = std::atoi(path.c_str() + 5);
                const std::string field = path.substr(dot + 1);
                if (is_bool) game.set_girl_bool(slot, girl, field.c_str(), value == "true");
                else game.set_girl_int(slot, girl, field.c_str(), std::atoi(value.c_str()));
            } else {
                std::fprintf(stderr, "%s: expected slot.<field> or girl.<id>.<field>\n", argv[a]);
                return 2;
            }
            std::printf("%s = %s\n", path.c_str(), value.c_str());
        }
        std::vector<std::uint8_t> out;
        game.write(&out);
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        if (!ok) return 1;
        nectar::save::SaveGame again;
        if (!load_save(argv[4], &again)) return 1;
        std::printf("wrote %s (%zu bytes); read back:\n", argv[4], out.size());
        print_slots(again);
        return 0;
    }
    if ((cmd == "give" || cmd == "panties") && argc >= 6) {
        // A slot set up for testing: items into the inventory's
        // empty slots, or girls' gotPanties.
        if (std::string(argv[2]) == argv[4]) {
            std::fprintf(stderr, "<out> must not be the save itself\n");
            return 2;
        }
        nectar::save::SaveGame game;
        if (!load_save(argv[2], &game)) return 1;
        const int slot = std::atoi(argv[3]) - 1;
        if (cmd == "give") {
            std::vector<nectar::save::SaveGame::ItemEntry> inv = game.item_list(slot, "inventory");
            if (inv.empty()) {
                std::fprintf(stderr, "slot %d has no inventory (unused?)\n", slot + 1);
                return 1;
            }
            for (int a = 5; a < argc; ++a) {
                const int item = std::atoi(argv[a]);
                bool placed = false;
                for (auto& e : inv) {
                    if (!placed && e.item == 0 && e.present == 0) e.item = item, placed = true;
                }
                std::printf("item %d: %s\n", item, placed ? "placed" : "no room");
            }
            game.set_item_list(slot, "inventory", inv);
        } else {
            for (int a = 5; a < argc; ++a) {
                const int girl = std::atoi(argv[a]);
                game.set_girl_bool(slot, girl, "gotPanties", true);
                std::printf("girl %d: gotPanties\n", girl);
            }
        }
        std::vector<std::uint8_t> out;
        game.write(&out);
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        if (!ok) return 1;
        nectar::save::SaveGame again;
        if (!load_save(argv[4], &again)) return 1;
        std::printf("wrote %s (%zu bytes); read back:\n", argv[4], out.size());
        print_slots(again);
        return 0;
    }
    return usage();
}
