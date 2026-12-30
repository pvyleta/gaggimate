// Only the wide display's builds have drinks; the others carry nothing of this file.
#ifdef GM_DRINKS

#include "DrinkStore.h"

#include <display/core/ProfileManager.h>
#include <esp_log.h>

namespace {
constexpr const char *TAG = "DrinkStore";
constexpr size_t kSeedDrinks = 4; // one home page
} // namespace

DrinkStore::DrinkStore(fs::FS *fs, const char *path, ProfileManager *profiles) : _fs(fs), _path(path), _profiles(profiles) {}

void DrinkStore::setup() {
    if (!_fs->exists(_path)) {
        seed(true);
        return;
    }
    bool unusable = false;
    if (load(unusable))
        return;
    if (unusable) {
        // Readable, but no drink in it passes here (a newer build's, or all their profiles gone): the file stays for a
        // rollback, and seeded drinks stand in until the next save.
        seed(false);
        return;
    }
    // Kept for a look by hand, and out of the way: the seeded drinks are written in its place.
    const String bad = _path + ".bad";
    _fs->remove(bad);
    if (_fs->rename(_path, bad))
        ESP_LOGW(TAG, "Kept the damaged %s as %s", _path.c_str(), bad.c_str());
    seed(true);
}

std::vector<drinks::Drink> DrinkStore::list() const {
    std::lock_guard<std::mutex> guard(_lock);
    return _list;
}

drinks::Error DrinkStore::save(const std::vector<drinks::Drink> &list, uint32_t base) {
    auto exists = [this](const std::string &id) { return _profiles->profileExists(String(id.c_str())); };
    const drinks::Error err = drinks::validate(list, exists);
    if (err != drinks::Error::None)
        return err;
    std::lock_guard<std::mutex> guard(_lock);
    if (base != drinks::revision(_list))
        return drinks::Error::Stale;
    const int i = drinks::indexOf(list, _selectedId);
    const std::string selectedId = i < 0 ? std::string() : list[i].id;
    // Stored first and only then taken: a save the flash refused changes nothing, and says so.
    if (!write(list, selectedId)) {
        ESP_LOGW(TAG, "Could not write %s", _path.c_str());
        return drinks::Error::WriteFailed;
    }
    _list = list;
    _selectedId = selectedId;
    return drinks::Error::None;
}

bool DrinkStore::selected(drinks::Drink &out) const {
    std::lock_guard<std::mutex> guard(_lock);
    const int i = drinks::indexOf(_list, _selectedId);
    if (i < 0)
        return false;
    out = _list[i];
    return true;
}

bool DrinkStore::select(const std::string &id, drinks::Drink &out, const std::string *profileId) {
    std::lock_guard<std::mutex> guard(_lock);
    for (const auto &d : _list) {
        if (d.id == id) {
            out = d;
            if (profileId != nullptr && d.profileId != *profileId)
                return false; // changed since the caller looked: nothing is recorded
            // Kept in memory only: a restart starts with the first drink anyway, and a tap need not write the flash.
            _selectedId = id;
            return true;
        }
    }
    return false;
}

void DrinkStore::toJson(const drinks::Drink &d, JsonObject obj) {
    obj["id"] = d.id.c_str();
    obj["name"] = d.name.c_str();
    obj["icon"] = drinks::iconName(d.icon);
    obj["profile"] = d.profileId.c_str();
    obj["weight"] = d.weightG;
    obj["after"] = drinks::afterName(d.after);
    obj["steamTimeout"] = d.steamTimeoutMin;
    obj["grind"] = d.grindFirst;
}

drinks::Drink DrinkStore::fromJson(JsonObjectConst obj) {
    drinks::Drink d;
    d.id = obj["id"] | "";
    d.name = obj["name"] | "";
    d.icon = drinks::iconFromName(obj["icon"] | "auto");
    d.profileId = obj["profile"] | "";
    d.weightG = obj["weight"] | 0.0f;
    d.after = drinks::afterFromName(obj["after"] | "none");
    // Missing, the default; anything but a whole number that fits stays out of range, so that validate() refuses it.
    const JsonVariantConst timeout = obj["steamTimeout"];
    const long minutes = timeout.isNull() ? drinks::kDefaultSteamTimeoutMin : timeout.is<long>() ? timeout.as<long>() : 0;
    d.steamTimeoutMin = minutes > 0 && minutes <= 255 ? static_cast<uint8_t>(minutes) : 0;
    d.grindFirst = obj["grind"] | false;
    return d;
}

void DrinkStore::toJson(JsonObject out) const {
    std::lock_guard<std::mutex> guard(_lock);
    auto arr = out["drinks"].to<JsonArray>();
    for (const auto &d : _list)
        toJson(d, arr.add<JsonObject>());
    const int i = drinks::indexOf(_list, _selectedId);
    out["selected"] = i < 0 ? "" : _list[i].id.c_str();
    out["rev"] = drinks::revision(_list);
}

bool DrinkStore::load(bool &unusable) {
    File file = _fs->open(_path, "r");
    if (!file)
        return false;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, file);
    file.close();
    if (err) {
        ESP_LOGW(TAG, "Unreadable %s: %s", _path.c_str(), err.c_str());
        return false;
    }
    if (!doc["drinks"].is<JsonArrayConst>()) {
        ESP_LOGW(TAG, "No drinks list in %s", _path.c_str());
        return false;
    }
    std::vector<drinks::Drink> list;
    for (JsonObjectConst obj : doc["drinks"].as<JsonArrayConst>())
        list.push_back(fromJson(obj));
    // The file stays as it is until the next save: a rollback to this build keeps the drinks it cannot read.
    auto exists = [this](const std::string &id) { return _profiles->profileExists(String(id.c_str())); };
    const std::vector<drinks::Drink> kept = drinks::keepValid(list, exists);
    if (kept.empty() && !list.empty()) {
        unusable = true;
        return false;
    }
    if (kept.size() != list.size())
        ESP_LOGW(TAG, "Left out %u of the drinks in %s", static_cast<unsigned>(list.size() - kept.size()), _path.c_str());
    std::lock_guard<std::mutex> guard(_lock);
    _list = kept;
    _selectedId = doc["selected"] | "";
    return true;
}

bool DrinkStore::write(const std::vector<drinks::Drink> &list, const std::string &selectedId) const {
    JsonDocument doc;
    auto arr = doc["drinks"].to<JsonArray>();
    for (const auto &d : list)
        toJson(d, arr.add<JsonObject>());
    doc["selected"] = selectedId.c_str();
    // Write a temp file and rename it over the old one, as ProfileManager does, so a failed write never truncates it.
    const String tmp = _path + ".tmp";
    File file = _fs->open(tmp, "w");
    if (!file)
        return false;
    bool ok = serializeJson(doc, file) > 0;
    file.close();
    return ok && (_fs->rename(tmp, _path) || (_fs->remove(_path) && _fs->rename(tmp, _path)));
}

void DrinkStore::seed(bool persist) {
    std::vector<drinks::Drink> list;
    std::vector<String> ids = _profiles->getFavoritedProfiles(true);
    if (ids.empty())
        ids.push_back(_profiles->getSelectedProfile().id);
    for (const auto &id : ids) {
        Profile profile;
        if (list.size() >= kSeedDrinks || !_profiles->loadProfile(id, profile) || profile.utility)
            continue;
        drinks::Drink d;
        d.id = std::string("d") + std::to_string(list.size() + 1);
        d.name = drinks::utf8Prefix(profile.label.c_str(), drinks::kMaxNameLength);
        d.profileId = id.c_str();
        list.push_back(d);
    }
    std::lock_guard<std::mutex> guard(_lock);
    _list = list;
    _selectedId = list.empty() ? std::string() : list.front().id;
    if (persist && !write(_list, _selectedId))
        ESP_LOGW(TAG, "Could not write %s", _path.c_str());
    ESP_LOGI(TAG, "Seeded %u drinks", static_cast<unsigned>(list.size()));
}

#endif // GM_DRINKS
