#ifndef DRINKS_H
#define DRINKS_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Drinks for the wide display's home screen (#381): a drink is a profile plus a target weight, what happens after the
// shot, and an icon. The list's order is the home screen's order, and the first drink is the default one the machine
// heats for. DrinkStore keeps the list in a JSON file; this header holds the rules, so the host tests can check them.
// Pure, no Arduino: test/fork/test_drinks.
namespace drinks {

constexpr size_t kMaxDrinks = 16;     // sixteen columns in the home's scrolling row
constexpr size_t kMaxNameLength = 24; // characters; about 10 fit under a button, the web UI shows the rest
constexpr size_t kMaxIdLength = 32;   // bytes
constexpr float kMinWeightG = 5.0f;
constexpr float kMaxWeightG = 500.0f;
constexpr uint8_t kMinSteamTimeoutMin = 1;
constexpr uint8_t kMaxSteamTimeoutMin = 30;
constexpr uint8_t kDefaultSteamTimeoutMin = 10;
// Under this weight a drink without milk gets the espresso cup; at or above it the lungo glass.
constexpr float kEspressoMaxWeightG = 50.0f;

enum class AfterShot : uint8_t { None, Steam, Standby };

// The icons the builder offers. Auto picks one from the drink itself (iconFor()).
enum class Icon : uint8_t { Auto, Espresso, Cup, Lungo, Latte, Cappuccino, Cortado, Mug, Takeaway, Americano, Bean };

struct Drink {
    std::string id;
    std::string name;
    Icon icon = Icon::Auto;
    std::string profileId;
    float weightG = 0.0f; // 0: the profile's own end
    AfterShot after = AfterShot::None;
    uint8_t steamTimeoutMin = kDefaultSteamTimeoutMin;
    bool grindFirst = false; // the first press grinds, the next brews (#424); only with a grinder set up
};

enum class Error : uint8_t {
    None,
    TooMany,
    NoId,
    IdTooLong,
    DuplicateId,
    NoName,
    NameTooLong,
    UnknownProfile,
    BadWeight,
    BadTimeout,
    NoList,
    Stale,
    WriteFailed,
};

inline const char *errorText(Error e) {
    switch (e) {
    case Error::None:
        return "";
    case Error::TooMany:
        return "Too many drinks";
    case Error::NoId:
        return "Drink without an id";
    case Error::IdTooLong:
        return "Drink id too long";
    case Error::DuplicateId:
        return "Two drinks with the same id";
    case Error::NoName:
        return "Drink without a name";
    case Error::NameTooLong:
        return "Drink name too long";
    case Error::UnknownProfile:
        return "Drink uses a profile that does not exist";
    case Error::BadWeight:
        return "Drink weight out of range";
    case Error::BadTimeout:
        return "Steam timeout out of range";
    case Error::NoList:
        return "No drinks list";
    case Error::Stale:
        return "The drinks changed elsewhere: reload the page";
    case Error::WriteFailed:
        return "Could not save the drinks";
    }
    return "Invalid drink";
}

struct NamedIcon {
    Icon icon;
    const char *name;
};
constexpr NamedIcon kIconNames[] = {
    {Icon::Auto, "auto"},         {Icon::Espresso, "espresso"},     {Icon::Cup, "cup"},         {Icon::Lungo, "lungo"},
    {Icon::Latte, "latte"},       {Icon::Cappuccino, "cappuccino"}, {Icon::Cortado, "cortado"}, {Icon::Mug, "mug"},
    {Icon::Takeaway, "takeaway"}, {Icon::Americano, "americano"},   {Icon::Bean, "bean"},
};

inline const char *iconName(Icon icon) {
    for (const auto &n : kIconNames)
        if (n.icon == icon)
            return n.name;
    return "auto";
}

// An unknown name reads as Auto, so a file from a newer build still loads.
inline Icon iconFromName(const char *name) {
    if (name != nullptr)
        for (const auto &n : kIconNames)
            if (std::strcmp(n.name, name) == 0)
                return n.icon;
    return Icon::Auto;
}

inline const char *afterName(AfterShot after) {
    switch (after) {
    case AfterShot::Steam:
        return "steam";
    case AfterShot::Standby:
        return "standby";
    default:
        return "none";
    }
}

inline AfterShot afterFromName(const char *name) {
    if (name != nullptr && std::strcmp(name, "steam") == 0)
        return AfterShot::Steam;
    if (name != nullptr && std::strcmp(name, "standby") == 0)
        return AfterShot::Standby;
    return AfterShot::None;
}

// The icon the home screen shows. Auto follows the drink, so it stays right when its weight or after-shot step changes:
// steam afterwards means milk, so the cappuccino cup; else the espresso cup under 50 g and the lungo glass from 50 g.
// profileWeightG stands in when the drink keeps its profile's own end (weightG 0).
inline Icon iconFor(const Drink &d, float profileWeightG = 0.0f) {
    if (d.icon != Icon::Auto)
        return d.icon;
    if (d.after == AfterShot::Steam)
        return Icon::Cappuccino;
    const float w = d.weightG > 0.0f ? d.weightG : profileWeightG;
    return w > 0.0f && w >= kEspressoMaxWeightG ? Icon::Lungo : Icon::Espresso;
}

// The characters in a UTF-8 string, as the web UI counts them: every byte but a continuation byte starts one.
inline size_t utf8Length(const std::string &s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80)
            n++;
    return n;
}

// The first chars characters of a UTF-8 string, never ending inside one: a browser closes a WebSocket that delivers
// invalid UTF-8.
inline std::string utf8Prefix(const std::string &s, size_t chars) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i++)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && n++ == chars)
            return s.substr(0, i);
    return s;
}

// Checks one drink, all but the list's own rules (count, unique ids).
template <typename ProfileExists> Error validateDrink(const Drink &d, ProfileExists profileExists) {
    if (d.id.empty())
        return Error::NoId;
    if (d.id.size() > kMaxIdLength)
        return Error::IdTooLong;
    if (d.name.empty())
        return Error::NoName;
    if (utf8Length(d.name) > kMaxNameLength)
        return Error::NameTooLong;
    if (!profileExists(d.profileId))
        return Error::UnknownProfile;
    if (d.weightG != 0.0f && (d.weightG < kMinWeightG || d.weightG > kMaxWeightG))
        return Error::BadWeight;
    if (d.steamTimeoutMin < kMinSteamTimeoutMin || d.steamTimeoutMin > kMaxSteamTimeoutMin)
        return Error::BadTimeout;
    return Error::None;
}

// Checks a whole list as the web UI saves it. profileExists answers for a profile id.
template <typename ProfileExists> Error validate(const std::vector<Drink> &list, ProfileExists profileExists) {
    if (list.size() > kMaxDrinks)
        return Error::TooMany;
    for (size_t i = 0; i < list.size(); i++) {
        for (size_t j = 0; j < i; j++)
            if (list[j].id == list[i].id)
                return Error::DuplicateId;
        const Error err = validateDrink(list[i], profileExists);
        if (err != Error::None)
            return err;
    }
    return Error::None;
}

// The drinks a file holds that still pass: one that a newer build wrote with wider limits, or whose profile is gone,
// stays out rather than failing the whole file. Duplicates and drinks past the limit drop too.
template <typename ProfileExists> std::vector<Drink> keepValid(const std::vector<Drink> &list, ProfileExists profileExists) {
    std::vector<Drink> kept;
    for (const Drink &d : list) {
        if (kept.size() >= kMaxDrinks || validateDrink(d, profileExists) != Error::None)
            continue;
        bool duplicate = false;
        for (const Drink &k : kept)
            duplicate = duplicate || k.id == d.id;
        if (!duplicate)
            kept.push_back(d);
    }
    return kept;
}

// A fingerprint of the list as stored, which the web UI sends back with a save: a save made from an older list is
// refused, so that a stale tab does not undo what another one changed. Same content, same fingerprint, across restarts.
inline uint32_t revision(const std::vector<Drink> &list) {
    uint32_t h = 2166136261u; // FNV-1a
    auto mix = [&h](const void *data, size_t n) {
        const auto *p = static_cast<const unsigned char *>(data);
        for (size_t i = 0; i < n; i++)
            h = (h ^ p[i]) * 16777619u;
    };
    for (const Drink &d : list) {
        mix(d.id.data(), d.id.size());
        mix("\x1F", 1);
        mix(d.name.data(), d.name.size());
        mix("\x1F", 1);
        mix(d.profileId.data(), d.profileId.size());
        mix("\x1F", 1);
        const int32_t weight = static_cast<int32_t>(d.weightG * 10.0f + (d.weightG >= 0 ? 0.5f : -0.5f));
        const uint8_t small[] = {static_cast<uint8_t>(d.icon), static_cast<uint8_t>(d.after), d.steamTimeoutMin,
                                 static_cast<uint8_t>(d.grindFirst)};
        mix(&weight, sizeof(weight));
        mix(small, sizeof(small));
    }
    return h;
}

// The index of the drink with this id, or the default (0) when it is gone; -1 for an empty list.
inline int indexOf(const std::vector<Drink> &list, const std::string &id) {
    if (list.empty())
        return -1;
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].id == id)
            return static_cast<int>(i);
    return 0;
}

// The weight change that brings a profile whose brew ends at profileWeightG to the drink's weight: what
// Profile::adjustVolumetricTarget() takes. 0 when the drink keeps the profile's end or the profile has no weight end.
inline float weightAdjustment(const Drink &d, float profileWeightG) {
    if (d.weightG <= 0.0f || profileWeightG <= 0.0f)
        return 0.0f;
    return d.weightG - profileWeightG;
}

} // namespace drinks

#endif // DRINKS_H
