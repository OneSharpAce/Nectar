#pragma once
// The PC game's save (four slots and the shared settings) on top of the
// BinaryFormatter graph (nrbf.h). Reads what Nectar's screens show, changes
// values in place, and writes the graph back, so everything Nectar doesn't
// know about (and every field a newer game version added) stays as the PC
// wrote it.

#include "nectar/save/nrbf.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nectar::save {

// What a save slot's card shows (as the PC's load screen fills it), and the
// tutorial's progress.
struct SlotSummary {
    bool started = false;
    int gender = 0;   // the player's gender: 0 male, 1 female
    int difficulty = 1; // difficulty: 0 easy, 1 normal, 2 hard
    int minutes = 0;  // game minutes played
    int girl = 0;     // the current girl (a girl definition's id)
    int location = 0; // the current location (a location definition's id)
    int money = 0, hunie = 0;
    int percent = 0;  // the PC's completion percent
    bool tutorial_complete = true; // the tutorial done (dates use their outfits only after it)
    int tutorial_step = 3;         // the tutorial's step (-1 a new game; one more each arrival until done)
    bool cellphone_unlocked = true; // the phone unlocked (Kyu hands the HunieBee over in the opening)
};

// The settings the PC keeps in the save, shared by the slots.
struct SavedSettings {
    int music_volume = 10, sound_volume = 10, voice_volume = 10; // 0..10
    int voice = 0; // voice: 0 full voice, 1 boops
    int limit = 0; // the limit setting: 0 high, 1 medium, 2 low
    bool censored = true;
};

class SaveGame {
public:
    bool load(const std::uint8_t* data, std::size_t size, std::string* error);
    // A new save of four slots, as the PC makes it on the game's first
    // launch: every slot as the PC's reset leaves it (built field by field,
    // nothing copied from a save).
    void create();
    // The January 23, 2015 build's saves (the game converted from it): its
    // slots have no Valentine's update fields (the three counters, the
    // ending, the panties turned in, Alpha Mode), so a new save is made
    // without them and a loaded one isn't given them (repair_old_slots).
    // Set before loading or creating; every SaveGame follows it.
    static void set_january_format(bool on) { january_format_ = on; }
    static bool january_format() { return january_format_; }
    // A save in another 3DS port's format (HuniePop3DS: "HPBF1"), which the
    // PC can't read: true when the data starts with its mark.
    static bool is_hpbf(const std::uint8_t* data, std::size_t size);
    // A PC save made from one: a new save (create()) with every value the
    // file holds copied in by name. `dropped`: how many values had no
    // place in the PC's save (0 for a whole one). False (and nothing
    // loaded) if the file can't be read.
    bool load_hpbf(const std::uint8_t* data, std::size_t size, std::string* error, int* dropped = nullptr);
    bool loaded() const { return root_ >= 0; }
    void write(std::vector<std::uint8_t>* out) const;

    int slot_count() const { return static_cast<int>(slots_.size()); }
    SlotSummary slot(int index) const;
    bool any_started() const;

    SavedSettings settings() const;
    void set_settings(const SavedSettings& s);

    // As the PC resets a slot: the slot becomes an unused slot, copied
    // from one of the save's own unused slots (as the PC writes them), or,
    // when every slot is in use, a blank one from create().
    bool erase(int index);

    // For the photo gallery: a girl's earned photos in a slot (indexes into
    // her photos), by her girl definition id; and the message ids a slot has
    // received. Empty for a missing slot or girl.
    std::vector<int> photos_earned(int index, int girl_id) const;
    std::vector<int> messages(int index) const;
    // A slot's List<int> (pantiesTurnedIn, tossedItems). Empty for a missing
    // slot or list.
    std::vector<int> slot_int_list(int index, const char* list) const;
    void set_slot_int_list(int index, const char* list, const std::vector<int>& values); // (pantiesTurnedIn)
    // A slot's texts (newest first as the PC keeps them): each one's message
    // definition id, when it came (in game minutes) and whether it's been read.
    struct MessageEntry {
        int id = -1, timestamp = 0;
        bool viewed = false;
    };
    std::vector<MessageEntry> message_list(int index) const;
    // The gift slots (an array of item records, 6 on the PC): each slot's
    // item definition id, 0 for an empty slot. Empty for a missing slot.
    std::vector<int> gifts(int index) const;
    // An item list of a slot: "inventory" (30), "gifts" or "dateGifts" (6):
    // each entry's item id and wrapped present's id (0: none). Empty for a
    // missing slot or list.
    struct ItemEntry {
        int item = 0, present = 0;
    };
    std::vector<ItemEntry> item_list(int index, const char* list) const;
    // A Store list of a slot: "storeGifts", "storeUnique", "storeFood",
    // "storeDrinks" (12 each): item id and sold out flag. Empty for a missing
    // slot or list.
    struct StoreEntry {
        int item = 0;
        bool sold_out = false;
    };
    std::vector<StoreEntry> store_list(int index, const char* list) const;
    // A girl's record in a slot (false if the slot or girl isn't there); the
    // filled inventory slots (30 on the PC) and the store gifts not sold out
    // (what the action menu's sub-labels read, as the PC refreshes them).
    struct GirlState {
        int met_status = 0, relationship_level = 1, appetite = 0, inebriation = 0;
        bool day_dated = false;
        bool love_potion_used = false; // the love potion used (the puzzle's rewards double)
        bool got_panties = false;      // her panties won: the bonus round won once
        int unique_gifts = 0; // how many unique gifts she's had
        std::vector<int> unique_gift_positions; // her unique gifts: positions in her unique gift list, as the PC saves them
        // Talk With Her: the details known (detail type bit by bit,
        // details[]), the last quizzes and questions asked (indexes into her
        // talk lists, oldest first).
        unsigned details = 0;
        std::vector<int> recent_quizzes, recent_questions;
        // Her profile: her collection's items she has (indexes into her 24).
        // Photos earned: photos_earned.
        std::vector<int> collection;
    };
    bool girl_state(int index, int girl_id, GirlState* out) const;
    int inventory_count(int index) const;
    int store_in_stock(int index) const;

    // A girl's look in a slot (her record): her met status (0 locked,
    // 1 unmet, 2 unknown, 3 met), chosen hairstyle and outfit (indexes into
    // her hairstyles / outfits), and the ones she has unlocked. False if
    // the slot or girl isn't there.
    struct GirlLook {
        int met_status = 0, hairstyle = 0, outfit = 0;
        std::vector<int> hairstyles, outfits;
    };
    bool girl_look(int index, int girl_id, GirlLook* out) const;

    // Changes to a slot (the fields the PC writes as the game goes on), in
    // the loaded save; SaveStore::write writes it. Each does nothing for a
    // missing slot, girl or field.
    // The player's trait levels (a Dictionary<int, int> in the save, by
    // trait: talent, flirtation, romance, sexuality, passion,
    // sensitivity, charisma, luck; 0..6). Missing ones read 0; setting one
    // the save doesn't have does nothing.
    static constexpr int kTraits = 8;
    void trait_levels(int index, int out[kTraits]) const;
    void set_trait_level(int index, int trait, int level);
    bool slot_bool(int index, const char* field) const;           // a slot's <field>
    int slot_int(int index, const char* field, int fallback = 0) const; // a slot's <field> (the date counts)
    void set_slot_int(int index, const char* field, int value);   // a slot's <field>
    void set_slot_bool(int index, const char* field, bool value);
    void set_girl_int(int index, int girl_id, const char* field, int value); // a girl's <field> in the slot
    void set_girl_bool(int index, int girl_id, const char* field, bool value);
    // A girl's details known (bit by bit, details[]) and an int list of hers
    // (recentQuizzes, recentQuestions, uniqueGifts, photosEarned) replaced.
    void set_girl_details(int index, int girl_id, unsigned details);
    void set_girl_list(int index, int girl_id, const char* list, const std::vector<int>& values);
    // An item array (inventory, gifts, dateGifts: item records) and a Store
    // list (storeGifts ...: store item records) rewritten.
    void set_item_list(int index, const char* list, const std::vector<ItemEntry>& items);
    void set_store_list(int index, const char* list, const std::vector<StoreEntry>& items);
    // The texts (newest first) rewritten: read flags, and new ones added in
    // front (a text's record copied from one already there, or made from
    // the texts' layout in a slot with none). False for a missing slot.
    bool set_messages(int index, const std::vector<MessageEntry>& list);

    nrbf::Document& document() { return doc_; }

private:
    int int_member(int object, const char* name, int fallback = 0) const;
    bool bool_member(int object, const char* name, bool fallback = false) const;
    void set_int(int object, const char* name, int value);
    void set_bool(int object, const char* name, bool value);
    int list_count(int list) const;               // List<T>._size
    // A List<T>'s items replaced (its array grown as List<T> grows it, by
    // doubling from 4); its _size and _version updated.
    void list_set(int list, const std::vector<nrbf::Value>& values);
    int slot_object(int index) const;            // the slot's object, or -1
    // A List<T>'s items (the first _size of _items), or nothing.
    std::vector<const nrbf::Value*> list_items(int list) const;
    int girl_save(int save_file, int girl_id) const; // her record in the slot's girls, or -1
    int new_message_record(); // a text's record at zero (its class added if the save has none), or -1
    void repair_old_slots();  // the PC's slot check at load: a slot from before Alpha Mode gets its fields
    void strip_valentine_fields(); // the January 23 build's: a slot loses them (as its PC would, saving)
    static bool january_format_;
    // A slot's array of item records: each one's field.
    std::vector<int> array_item_ids(int index, const char* array, const char* field) const;
    int percent_complete(int save_file) const;

    nrbf::Document doc_;
    int root_ = -1;
    int slot_array_ = -1;
    std::vector<int> slots_; // the slots' objects
};

// The PC's clock rules (minutes since the game started).
enum class Daytime { Morning, Afternoon, Evening, Night };
Daytime daytime(int minutes);
// The calendar day, with night_same_day: 1.., the day count wrapped past 30.
int calendar_day(int minutes, bool night_same_day);
// 0 Monday .. 6 Sunday (the weekday, with night_same_day).
int weekday(int minutes, bool night_same_day);
// The card's date and time lines: "Saturday 03", "Afternoon".
std::string date_text(int minutes);
const char* daytime_text(Daytime d);

} // namespace nectar::save
