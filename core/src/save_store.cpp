#include "nectar/core/save_store.h"

#include "nectar/core/scene.h"
#include "nectar/formats/container.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nectar::core {
namespace {

constexpr const char* kSave = "saves/HuniePopSaveData1.game";
constexpr const char* kSaveOld = "saves/HuniePopSaveData.game";       // (the January 23 build's own)
constexpr const char* kBackup = "saves/HuniePopSaveData1.game.bak";
constexpr const char* kBackupOld = "saves/HuniePopSaveData.game.bak";
constexpr const char* kHpbfCopy = "saves/HuniePopSaveData1.game.HPBF1"; // a HuniePop3DS save's original
constexpr const char* kOtherPort = "../HuniePop3DS/data/save/HuniePopSaveData1.game"; // HuniePop3DS's save (read only)
constexpr const char* kBonus = "huniepop_kickstarter_bonus_6DAC2798E0.game";
constexpr const char* kPatch = "huniepop_uncensored_patch.game";
constexpr std::uint32_t kMaxFile = 4u << 20; // a save is ~40 KB

bool read_all(const char* path, std::vector<std::uint8_t>* out) {
    if (fs::finish_write(path)) nectar::platform::log("save: %s put in place from its .tmp (a write a power cut stopped)", path);
    std::uint32_t size = 0;
    if (!fs::file_size(path, &size) || size == 0 || size > kMaxFile) return false;
    out->resize(size);
    std::uint32_t got = 0;
    return fs::read_file(path, out->data(), size, &got) && got == size;
}

} // namespace

const char* SaveStore::save_path() const { return january_ ? kSaveOld : kSave; }
const char* SaveStore::other_save_path() const { return january_ ? kSave : kSaveOld; }
const char* SaveStore::backup_path() const { return january_ ? kBackupOld : kBackup; }

void SaveStore::load() {
    namespace plat = nectar::platform;
    read_game_info();
    read_names();
    read_bonus();
    std::uint32_t patch = 0;
    uncensor_patch_ = fs::file_size(kPatch, &patch);

    const char* path = save_path();
    if (!read_all(path, &loaded_bytes_)) {
        path = other_save_path();
        if (!read_all(path, &loaded_bytes_)) {
            // The PC's first launch: it makes a new save (four empty slots),
            // written at the first save (New Game needs a save to start in).
            loaded_bytes_.clear();
            game_.create();
            game_.write(&saved_bytes_); // (the settings' restore point, as a loaded save's)
            plat::log("save: none in %ssaves/: a new one made (every slot empty; written at the first save)%s", fs::root(),
                      game_.loaded() ? "" : " FAILED");
            return;
        }
    }
    std::string error;
    if (save::SaveGame::is_hpbf(loaded_bytes_.data(), loaded_bytes_.size())) {
        // Another port's format (HuniePop3DS), which the PC can't read:
        // the original kept beside it (a name no restore would use), then
        // a PC save made from it and written in its place.
        if (!fs::write_file(kHpbfCopy, loaded_bytes_.data(), static_cast<std::uint32_t>(loaded_bytes_.size()))) {
            plat::log("save: %s is in HuniePop3DS's format, but %s can't be written (left untouched; slots shown empty)",
                      path, kHpbfCopy);
            loaded_bytes_.clear();
            return;
        }
        int dropped = 0;
        if (!game_.load_hpbf(loaded_bytes_.data(), loaded_bytes_.size(), &error, &dropped)) {
            plat::log("save: %s: %s (left untouched, a copy in %s; slots shown empty)", path, error.c_str(), kHpbfCopy);
            loaded_bytes_.clear();
            return;
        }
        game_.write(&loaded_bytes_); // (the session's backup is then a PC save too)
        saved_bytes_ = loaded_bytes_;
        const bool written = fs::write_file(save_path(), loaded_bytes_.data(), static_cast<std::uint32_t>(loaded_bytes_.size()));
        int started = 0;
        for (int i = 0; i < game_.slot_count(); ++i) started += game_.slot(i).started ? 1 : 0;
        plat::log("save: %s was in HuniePop3DS's format: converted to the PC's%s (original kept as %s; %d of %d slots "
                  "started; %d values with no place)",
                  path, written ? "" : " (NOT written: written at the first save)", kHpbfCopy, started, game_.slot_count(),
                  dropped);
        return;
    }
    if (!game_.load(loaded_bytes_.data(), loaded_bytes_.size(), &error)) {
        plat::log("save: %s: %s (left untouched; slots shown empty)", path, error.c_str());
        loaded_bytes_.clear();
        return;
    }
    saved_bytes_ = loaded_bytes_;
    int started = 0;
    for (int i = 0; i < game_.slot_count(); ++i) started += game_.slot(i).started ? 1 : 0;
    plat::log("save: %s, %d of %d slots started", path, started, game_.slot_count());
}

bool SaveStore::read_other_port(save::SaveGame* out, std::vector<std::uint8_t>* bytes, bool* hpbf, std::string* error) {
    if (!read_all(kOtherPort, bytes)) {
        *error = "none";
        return false;
    }
    *hpbf = save::SaveGame::is_hpbf(bytes->data(), bytes->size());
    return *hpbf ? out->load_hpbf(bytes->data(), bytes->size(), error) : out->load(bytes->data(), bytes->size(), error);
}

bool SaveStore::other_port_offer() const {
    if (has_save() && game_.any_started()) return false;
    save::SaveGame other;
    std::vector<std::uint8_t> bytes;
    bool hpbf = false;
    std::string error;
    if (!read_other_port(&other, &bytes, &hpbf, &error)) {
        if (error != "none") platform::log("save: HuniePop3DS's save not offered (%s)", error.c_str());
        return false;
    }
    if (!other.any_started()) {
        platform::log("save: HuniePop3DS's save not offered (no slot started)");
        return false;
    }
    platform::log("save: HuniePop3DS's save offered (%s format)", hpbf ? "its HPBF1" : "the PC's");
    return true;
}

bool SaveStore::import_other_port() {
    namespace plat = nectar::platform;
    save::SaveGame other;
    std::vector<std::uint8_t> original;
    bool hpbf = false;
    std::string error;
    if (!read_other_port(&other, &original, &hpbf, &error)) {
        plat::log("save: HuniePop3DS's save can't be read (%s): not imported", error.c_str());
        return false;
    }
    if (hpbf && !fs::write_file(kHpbfCopy, original.data(), static_cast<std::uint32_t>(original.size()))) {
        plat::log("save: %s can't be written: not imported", kHpbfCopy);
        return false;
    }
    std::vector<std::uint8_t> bytes;
    other.write(&bytes);
    if (!fs::write_file(save_path(), bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
        plat::log("save: can't write %s: not imported", save_path());
        return false;
    }
    game_ = std::move(other);
    loaded_bytes_ = bytes; // (the session's backup: this save)
    saved_bytes_ = std::move(bytes);
    backed_up_ = false;
    int started = 0;
    for (int i = 0; i < game_.slot_count(); ++i) started += game_.slot(i).started ? 1 : 0;
    plat::log("save: HuniePop3DS's save imported (%s%s; %d of %d slots started)", hpbf ? "converted from HPBF1, original kept as " : "the PC's format",
              hpbf ? kHpbfCopy : "", started, game_.slot_count());
    apply_uncensor_rule(); // (as at the start: the PC's rule on the save's flag)
    return true;
}

bool SaveStore::write() {
    namespace plat = nectar::platform;
    if (!has_save()) return false;
    if (!backed_up_ && !loaded_bytes_.empty()) {
        // The session's starting save, before anything changes it.
        if (!fs::write_file(backup_path(), loaded_bytes_.data(), static_cast<std::uint32_t>(loaded_bytes_.size()))) {
            plat::log("save: can't write the backup %s: not saving", backup_path());
            return false;
        }
        backed_up_ = true;
    }
    std::vector<std::uint8_t> bytes;
    game_.write(&bytes);
    if (!fs::write_file(save_path(), bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
        plat::log("save: can't write %s", save_path());
        return false;
    }
    plat::log("save: written (%u bytes)", static_cast<unsigned>(bytes.size()));
    saved_bytes_ = std::move(bytes);
    return true;
}

bool SaveStore::write_settings() {
    namespace plat = nectar::platform;
    if (!has_save()) return false;
    // The restore point with the settings as they are now.
    save::SaveGame last;
    std::string error;
    if (saved_bytes_.empty() || !last.load(saved_bytes_.data(), saved_bytes_.size(), &error)) {
        plat::log("save: settings not written (no save to write them into: %s)", error.c_str());
        return false;
    }
    last.set_settings(game_.settings());
    std::vector<std::uint8_t> bytes;
    last.write(&bytes);
    if (!backed_up_ && !loaded_bytes_.empty()) {
        if (!fs::write_file(backup_path(), loaded_bytes_.data(), static_cast<std::uint32_t>(loaded_bytes_.size()))) {
            plat::log("save: can't write the backup %s: not saving", backup_path());
            return false;
        }
        backed_up_ = true;
    }
    if (!fs::write_file(save_path(), bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
        plat::log("save: can't write %s", save_path());
        return false;
    }
    plat::log("save: settings written (%u bytes)", static_cast<unsigned>(bytes.size()));
    saved_bytes_ = std::move(bytes);
    return true;
}

void SaveStore::discard_unsaved() {
    if (!has_save() || saved_bytes_.empty()) return;
    const save::SavedSettings settings = game_.settings();
    std::string error;
    if (!game_.load(saved_bytes_.data(), saved_bytes_.size(), &error)) {
        platform::log("save: can't restore the last save (%s)", error.c_str());
        return;
    }
    game_.set_settings(settings);
    platform::log("save: back to the last save point (unsaved changes dropped)");
}

bool SaveStore::apply_uncensor_rule() {
    if (!has_save()) return false;
    save::SavedSettings s = game_.settings();
    if (!s.censored || (censored_build_ && !uncensor_patch_)) return false;
    s.censored = false;
    game_.set_settings(s);
    write_settings();
    platform::log("save: uncensored (%s)", uncensor_patch_ ? "the patch file is there" : "the build isn't censored");
    return true;
}

bool SaveStore::set_uncensored(bool uncensored) {
    bool ok = true;
    if (uncensored) {
        const char nothing = 0;
        ok = fs::write_file(kPatch, &nothing, 0);
    } else {
        ok = fs::remove_file(kPatch);
    }
    std::uint32_t size = 0;
    uncensor_patch_ = fs::file_size(kPatch, &size);
    if (has_save()) {
        save::SavedSettings s = game_.settings();
        if (s.censored == uncensored) {
            s.censored = !uncensored;
            game_.set_settings(s);
            ok = write_settings() && ok;
        }
    }
    platform::log("save: %s by the Censorship menu (patch file %s)", uncensored ? "uncensored" : "censored",
                  uncensor_patch_ ? "there" : "gone");
    return ok;
}

bool SaveStore::uncensored() const {
    if (has_save()) return !game_.settings().censored;
    return !censored_build_ || uncensor_patch_;
}

void SaveStore::read_game_info() {
    char path[96];
    std::snprintf(path, sizeof path, "%s/manifest.bin", Scene::content_dir());
    std::vector<std::uint8_t> bytes;
    if (!read_all(path, &bytes)) return;
    const formats::FileView view{bytes.data(), bytes.size()};
    if (!view.valid(formats::kKindManifest, 1)) return;
    std::size_t n = 0;
    struct Info {
        std::uint32_t converter_version, file_count;
        std::uint8_t censored_version, game_build, reserved[6]; // game_build: 0 1.2.0 or later, 1 January 23
    };
    if (const auto* info = static_cast<const Info*>(view.section(formats::fourcc("MANI"), sizeof(Info), &n)); info && n) {
        censored_build_ = info->censored_version != 0;
        january_ = info->game_build == 1;
    }
    save::SaveGame::set_january_format(january_);
    if (const auto* str = static_cast<const std::uint32_t*>(view.section(formats::fourcc("MVER"), 4, &n)); str && n) {
        version_ = view.string(*str);
    }
}

void SaveStore::read_names() {
    names_.clear();
    char path[96];
    std::snprintf(path, sizeof path, "%s/names.txt", Scene::content_dir());
    std::vector<std::uint8_t> bytes;
    if (!read_all(path, &bytes)) return;
    std::string text(bytes.begin(), bytes.end());
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const std::size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1);
        if (b == std::string::npos) continue;
        Name n;
        n.girl = line.compare(0, a, "girl") == 0;
        n.id = std::atoi(line.c_str() + a + 1);
        n.name = line.substr(b + 1);
        if (!n.name.empty() && n.name.back() == '\r') n.name.pop_back();
        names_.push_back(std::move(n));
    }
}

void SaveStore::read_bonus() {
    // The Kickstarter file's love potions.
    love_potions_ = read_kickstarter_bonus();
}

int SaveStore::read_kickstarter_bonus() {
    // The Kickstarter bonus file, written by BinaryFormatter like the save: its love potions.
    std::vector<std::uint8_t> bytes;
    if (!read_all(kBonus, &bytes)) return -1;
    save::nrbf::Document doc;
    std::string error;
    if (!save::nrbf::read(bytes.data(), bytes.size(), &doc, &error)) {
        platform::log("bonus: %s: %s", kBonus, error.c_str());
        return -1;
    }
    const save::nrbf::ClassDef* def = doc.class_of(doc.root);
    const save::nrbf::Value* v = doc.member(doc.root, "lovePotionCount");
    if (!def || def->name != "CheatData" || !v || v->kind != save::nrbf::Value::Kind::Prim) {
        platform::log("bonus: %s isn't the Kickstarter bonus file", kBonus);
        return -1;
    }
    platform::log("bonus: Kickstarter file, %d love potions (given with a new game)", static_cast<int>(v->i));
    return static_cast<int>(v->i);
}

const char* SaveStore::girl_name(int id) const {
    for (const Name& n : names_) {
        if (n.girl && n.id == id) return n.name.c_str();
    }
    return "";
}

const char* SaveStore::location_name(int id) const {
    for (const Name& n : names_) {
        if (!n.girl && n.id == id) return n.name.c_str();
    }
    return "";
}

} // namespace nectar::core
