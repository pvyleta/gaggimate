#ifndef DRINK_STORE_H
#define DRINK_STORE_H

#include <ArduinoJson.h>
#include <FS.h>
#include <mutex>
#include <vector>

#include <Drinks.h>

class ProfileManager;

// Keeps the drinks (Drinks.h) in one JSON file next to the profiles: the list in home-screen order and the id of the
// selected drink. Seeds a list from the favourited profiles when there is none. The WebSocket handler and the display
// call it from different tasks, so every access holds a lock and hands out copies.
class DrinkStore {
  public:
    DrinkStore(fs::FS *fs, const char *path, ProfileManager *profiles);

    void setup();
    std::vector<drinks::Drink> list() const;
    // Validates and stores a whole list, as the web UI sends it. The selection follows its drink, else the default.
    drinks::Error save(const std::vector<drinks::Drink> &list);
    // The selected drink, else the default (first); false for an empty list.
    bool selected(drinks::Drink &out) const;
    // Remembers the drink with this id as selected; false when there is none. With profileId, only if the drink still
    // uses that profile: otherwise false, with the drink as stored in out.
    bool select(const std::string &id, drinks::Drink &out, const std::string *profileId = nullptr);

    static void toJson(const drinks::Drink &d, JsonObject obj);
    static drinks::Drink fromJson(JsonObjectConst obj);
    // Writes the list and the selected id as the WebSocket answers carry them.
    void toJson(JsonObject out) const;

  private:
    fs::FS *_fs;
    String _path;
    ProfileManager *_profiles;
    mutable std::mutex _lock;
    std::vector<drinks::Drink> _list;
    std::string _selectedId;

    bool load();
    bool write() const; // with _lock held
    void seed();
};

#endif // DRINK_STORE_H
