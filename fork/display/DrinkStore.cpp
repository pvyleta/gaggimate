#include "DrinkStore.h"

#include <display/core/ProfileManager.h>
#include <esp_log.h>

namespace {
constexpr const char *TAG = "DrinkStore";
constexpr size_t kSeedDrinks = 4; // one home page
} // namespace

DrinkStore::DrinkStore(fs::FS *fs, const char *path, ProfileManager *profiles) : _fs(fs), _path(path), _profiles(profiles) {}

void DrinkStore::setup() {
    if (!load())
        seed();
}

std::vector<drinks::Drink> DrinkStore::list() const {
    std::lock_guard<std::mutex> guard(_lock);
    return _list;
}

drinks::Error DrinkStore::save(const std::vector<drinks::Drink> &list) {
    auto exists = [this](const std::string &id) { return _profiles->profileExists(String(id.c_str())); };
    const drinks::Error err = drinks::validate(list, exists);
    if (err != drinks::Error::None)
        return err;
    std::lock_guard<std::mutex> guard(_lock);
    _list = list;
    const int i = drinks::indexOf(_list, _selectedId);
    _selectedId = i < 0 ? std::string() : _list[i].id;
    if (!write())
        ESP_LOGW(TAG, "Could not write %s", _path.c_str());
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
            if (_selectedId != id) {
                _selectedId = id;
                write();
            }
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
    d.steamTimeoutMin = obj["steamTimeout"] | drinks::kDefaultSteamTimeoutMin;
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
}

bool DrinkStore::load() {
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
    std::vector<drinks::Drink> list;
    for (JsonObjectConst obj : doc["drinks"].as<JsonArrayConst>())
        list.push_back(fromJson(obj));
    // A drink whose profile was deleted since stays out of the list rather than failing the whole file.
    std::vector<drinks::Drink> kept;
    for (auto &d : list)
        if (_profiles->profileExists(String(d.profileId.c_str())))
            kept.push_back(d);
    if (drinks::validate(kept, [](const std::string &) { return true; }) != drinks::Error::None) {
        ESP_LOGW(TAG, "Invalid drinks in %s; seeding new ones", _path.c_str());
        return false;
    }
    std::lock_guard<std::mutex> guard(_lock);
    _list = kept;
    _selectedId = doc["selected"] | "";
    return true;
}

bool DrinkStore::write() const {
    JsonDocument doc;
    auto arr = doc["drinks"].to<JsonArray>();
    for (const auto &d : _list)
        toJson(d, arr.add<JsonObject>());
    doc["selected"] = _selectedId.c_str();
    // Write a temp file and rename it over the old one, as ProfileManager does, so a failed write never truncates it.
    const String tmp = _path + ".tmp";
    File file = _fs->open(tmp, "w");
    if (!file)
        return false;
    bool ok = serializeJson(doc, file) > 0;
    file.close();
    return ok && (_fs->rename(tmp, _path) || (_fs->remove(_path) && _fs->rename(tmp, _path)));
}

void DrinkStore::seed() {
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
        d.name = std::string(profile.label.c_str()).substr(0, drinks::kMaxNameLength);
        d.profileId = id.c_str();
        list.push_back(d);
    }
    std::lock_guard<std::mutex> guard(_lock);
    _list = list;
    _selectedId = list.empty() ? std::string() : list.front().id;
    write();
    ESP_LOGI(TAG, "Seeded %u drinks", static_cast<unsigned>(list.size()));
}
