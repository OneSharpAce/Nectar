#pragma once
// The PC game's save on the SD card, and the game facts the title needs
// with it:
//   saves/HuniePopSaveData1.game   the save (falls back to
//                                  saves/HuniePopSaveData.game, as the PC's
//                                  save code does); written back as ...1.game.
//                                  The January 23 build's is its own name,
//                                  saves/HuniePopSaveData.game (falling back
//                                  to ...1.game), so it goes back to that PC
//                                  as it is
//   <the save>.bak                 the session's starting save, made
//                                  before the first write
//   saves/HuniePopSaveData1.game.HPBF1   a save found in HuniePop3DS's
//                                  format, as it was: the save is then
//                                  converted to the PC's and written back
//   ../HuniePop3DS/data/save/HuniePopSaveData1.game   HuniePop3DS's save
//                                  (read only): offered on the title
//   huniepop_kickstarter_bonus_6DAC2798E0.game   the Kickstarter bonus
//   content/manifest.bin, names.txt   the game's version, whether the build
//                                  itself is censored, girl/location names
// Without a save every slot is empty, as on a PC that has never saved.

#include "nectar/save/save_game.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nectar::core {

class SaveStore {
public:
    // Reads everything above; logs what it found.
    void load();

    bool has_save() const { return game_.loaded(); }
    save::SaveGame& game() { return game_; }
    const save::SaveGame& game() const { return game_; }
    // Writes the save (the backup first, once a session): the PC's save, at
    // its save points (a new game, the way to a normal location). It becomes
    // the restore point. False on an SD error.
    bool write();
    // A settings-only save, as the PC's: only the settings (the slots'
    // shared ones) are written, over the slots as the last write left them;
    // the session's unsaved changes stay unsaved (the Settings app, the
    // Censorship frame).
    bool write_settings();
    // Back to the title (the PC's quit): the slots as the last write (or the
    // load) left them, the settings as they are now. What happened since the
    // last save point (a date's location, its puzzle) is gone, as on the PC.
    void discard_unsaved();

    // The game's facts (content/manifest.bin): its version ("1.2.0"), and
    // whether the build is censored.
    const std::string& game_version() const { return version_; }
    bool censored_build() const { return censored_build_; }
    // The game was converted from the January 23, 2015 build (the
    // manifest's game build): its rules (no ending, no Alpha Mode...) and
    // its saves' format (save::SaveGame::set_january_format).
    bool january() const { return january_; }
    // The official patch file (huniepop_uncensored_patch.game) is there.
    bool uncensor_patch() const { return uncensor_patch_; }
    // The PC's rule (at its start): a censored save turns uncensored, and
    // is saved so, when the build isn't censored or the patch is there.
    // True if it changed the save.
    bool apply_uncensor_rule();
    // What the load screen's note says: the save's flag, or with no save the
    // flag a new save would get.
    bool uncensored() const;
    // The Censorship frame: Uncensored writes the patch file (empty; only
    // its existence counts) and clears the save's flag; Standard deletes the
    // file and sets it. The settings are written (write_settings). False if
    // a file couldn't be written or removed.
    bool set_uncensored(bool uncensored);

    // HuniePop3DS's save (sd:/3ds/HuniePop3DS/data/save/HuniePopSaveData1.game,
    // in its HPBF1 format or the PC's): worth offering when Nectar has no
    // started slot and it has one. Reads the file (the title calls it once,
    // as its picker opens).
    bool other_port_offer() const;
    // Takes that save in as Nectar's: an HPBF1 one converted (its original
    // kept as saves/HuniePopSaveData1.game.HPBF1), a PC one as it is; then
    // written. HuniePop3DS's file is only read. False (nothing changed) if
    // it can't be read or written.
    bool import_other_port();

    // The love potions a new game starts with: the Kickstarter bonus file's
    // count; -1 without it.
    int bonus_love_potions() const { return love_potions_; }

    // Names from content/names.txt ("" if unknown).
    const char* girl_name(int id) const;
    const char* location_name(int id) const;

private:
    // The save's file (and the other name, read when it's missing): the
    // January 23 build's own name for it, else 1.2.0's.
    const char* save_path() const;
    const char* other_save_path() const;
    const char* backup_path() const;
    void read_game_info();
    void read_names();
    void read_bonus();
    int read_kickstarter_bonus(); // its love potions, -1 without the file
    // HuniePop3DS's save read as a PC save (`hpbf`: it was in HPBF1);
    // false, with the reason, if it's missing or neither format.
    static bool read_other_port(save::SaveGame* out, std::vector<std::uint8_t>* bytes, bool* hpbf, std::string* error);

    save::SaveGame game_;
    std::vector<std::uint8_t> loaded_bytes_; // for the backup
    std::vector<std::uint8_t> saved_bytes_;  // the save as last written (or loaded): the restore point
    bool backed_up_ = false;
    std::string version_;
    bool censored_build_ = true;
    bool january_ = false;
    bool uncensor_patch_ = false;
    int love_potions_ = -1;
    struct Name {
        bool girl;
        int id;
        std::string name;
    };
    std::vector<Name> names_;
};

} // namespace nectar::core
