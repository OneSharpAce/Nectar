#pragma once
// The game's interface lines that are in its code rather than its assets:
// notices, store and gift lines, a few labels. Nectar's source
// keeps no words of them, only each line's fingerprint (FNV-1a of its UTF-8
// text, and its length). The converter finds them among the user strings of
// the player's HuniePop_Data/Managed/Assembly-CSharp.dll and writes
// content/strings.txt; the game reads that file at start
// (core/game_text.h). Shared by the converter and the runtime.

#include <cstddef>
#include <cstdint>

namespace nectar::formats {

enum class GameText : std::uint16_t {
    Unlocked, OutfitEnd, YouGot, PantiesEnd,
    Nutrition, Intoxication, Hunie,
    PresentReceived, PresentSent, PresentArrived,
    WeirdThingFromKyu, KyuPlushieFromKyu, AlphaModeActivated,
    GirlsUnderwear, PresentFromSkyGarden, ClickToOpenPresent, SpecialItem,
    Finished, NightDate, DayDate, OutOfStock, GiveTo,
    InventoryFullTagged, InventoryFull, ClickToOrderTagged, NotEnoughHunieTagged, CantAffordItem,
    NewMessageFrom, AlphaModeDate, DateWith, CantAffordUpgrade, TossItem, NotOnDate,
    YouveLearned, AddedToHunieBee, ReceivedQuote, QuoteFrom, YouGaveThe, QuoteTo, HunieBeeFromKyu,
    NoMessagesYet, SentBy, Random,
    Pleasure, Affection, Passion, Sentiment,
    NotGoodTimeToTravel, NoGirlsYet, StandardBuild,
    FoodType, NutritionValue, AlcoholicValue, GiftValue, SentimentNeeded, InStock, SaveData,
    HairstyleEnd, CantOrderWhileDatingTagged, StrayCatsHint,
    Count
};

struct GameTextEntry {
    const char* name;      // the key in strings.txt
    std::uint32_t hash;    // FNV-1a of the line's UTF-8 text
    std::uint16_t length;  // its UTF-8 length
    bool inner;            // the text of a tagged line, "[[text]tag]", without its tag
};

// In GameText's order.
inline constexpr GameTextEntry kGameTexts[] = {
    {"Unlocked", 0x818386A7u, 16, false},
    {"OutfitEnd", 0xC4E7A9B3u, 9, false},
    {"YouGot", 0x58E3F2B6u, 8, false},
    {"PantiesEnd", 0x49CFE0D8u, 9, false},
    {"Nutrition", 0x05810005u, 10, false},
    {"Intoxication", 0x19F70798u, 13, false},
    {"Hunie", 0x8E34FF34u, 6, false},
    {"PresentReceived", 0xBA43F97Au, 35, false},
    {"PresentSent", 0x47275B5Au, 28, false},
    {"PresentArrived", 0x76F0189Fu, 26, false},
    {"WeirdThingFromKyu", 0xF72E5C98u, 34, false},
    {"KyuPlushieFromKyu", 0x1332EA84u, 34, false},
    {"AlphaModeActivated", 0x47901DD4u, 21, false},
    {"GirlsUnderwear", 0xDCF3F891u, 15, false},
    {"PresentFromSkyGarden", 0xE322184Eu, 23, false},
    {"ClickToOpenPresent", 0xF7427706u, 27, false},
    {"SpecialItem", 0xBA55E6BFu, 12, false},
    {"Finished", 0x108A2811u, 10, false},
    {"NightDate", 0x019C8567u, 10, false},
    {"DayDate", 0x51DA60C3u, 8, false},
    {"OutOfStock", 0xAB215CBEu, 12, false},
    {"GiveTo", 0xAE8FD4C7u, 8, false},
    {"InventoryFullTagged", 0x16B67F51u, 35, false},
    {"InventoryFull", 0x16B67F51u, 35, true},
    {"ClickToOrderTagged", 0x2C5E4B6Du, 36, false},
    {"NotEnoughHunieTagged", 0x23C58582u, 34, false},
    {"CantAffordItem", 0x0E36AB60u, 35, true},
    {"NewMessageFrom", 0x53C9BDD4u, 27, false},
    {"AlphaModeDate", 0x817B4EABu, 17, false},
    {"DateWith", 0x27F3C5D9u, 10, false},
    {"CantAffordUpgrade", 0xA066B508u, 28, false},
    {"TossItem", 0xEDC955D5u, 9, false},
    {"NotOnDate", 0x45FB7A38u, 20, false},
    {"YouveLearned", 0x53BA6EB5u, 15, false},
    {"AddedToHunieBee", 0x365E1341u, 32, false},
    {"ReceivedQuote", 0x570EF0BCu, 10, false},
    {"QuoteFrom", 0xC31BBD29u, 7, false},
    {"YouGaveThe", 0x9E8D5F6Cu, 14, false},
    {"QuoteTo", 0x36535CAEu, 5, false},
    {"HunieBeeFromKyu", 0x75190E0Au, 30, false},
    {"NoMessagesYet", 0xD2F46522u, 18, false},
    {"SentBy", 0xB54C14E4u, 8, false},
    {"Random", 0x09542EE6u, 8, false},
    {"Pleasure", 0x3C150564u, 9, false},
    {"Affection", 0x94A36260u, 10, false},
    {"Passion", 0xB8EC319Cu, 8, false},
    {"Sentiment", 0x5B321AB4u, 10, false},
    {"NotGoodTimeToTravel", 0x466A2C76u, 26, false},
    {"NoGirlsYet", 0x22A1DA53u, 15, false},
    {"StandardBuild", 0x2C72F008u, 14, false},
    {"FoodType", 0x7705E16Fu, 9, false},
    {"NutritionValue", 0xC6FB8660u, 17, false},
    {"AlcoholicValue", 0x73343BE6u, 17, false},
    {"GiftValue", 0x764BA078u, 12, false},
    {"SentimentNeeded", 0xBEBA85B5u, 18, false},
    {"InStock", 0xB1521E12u, 9, false},
    {"SaveData", 0x41B30C59u, 11, false},
    {"HairstyleEnd", 0xC439E55Bu, 12, false},
    {"CantOrderWhileDatingTagged", 0xF5A54270u, 33, false},
    {"StrayCatsHint", 0xA4398571u, 60, false},
};
static_assert(sizeof kGameTexts / sizeof kGameTexts[0] == static_cast<std::size_t>(GameText::Count),
              "kGameTexts must list every GameText");

constexpr std::uint32_t fnv1a(const char* s, std::size_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<unsigned char>(s[i])) * 0x01000193u;
    return h;
}

// Room for all the lines together (they come to under 1 KB), in the runtime.
inline constexpr std::size_t kGameTextBytes = 2048;

}  // namespace nectar::formats
