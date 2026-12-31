#pragma once
#ifndef PROFILEMANAGER_H
#define PROFILEMANAGER_H
#include "PluginManager.h"
#include <FS.h>
#include <display/core/Settings.h>
#include <display/core/utils.h>
#include <display/models/profile.h>
#include <display/util/PsramStlAllocator.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// System profiles are seeded when missing, stay editable, live under utility and cannot be deleted.
constexpr const char *BACKFLUSH_PROFILE_ID = "flush";
constexpr const char *DESCALING_PROFILE_ID = "descale";

constexpr size_t MAX_FAVORITED_PROFILES = 10; // the web UI enforces the same limit

class ProfileManager {
  public:
    static bool isSystemProfile(const String &uuid);

    ProfileManager(fs::FS *fs, String dir, Settings &settings, PluginManager *plugin_manager);

    void setup();
    // Reads one profile file that is not in memory yet. The main loop calls it, so that all of them are soon after the start.
    void readAhead();
    std::vector<String> listProfiles();
    bool loadProfile(const String &uuid, Profile &outProfile);
    bool saveProfile(Profile &profile);
    bool deleteProfile(const String &uuid);
    bool profileExists(const String &uuid);
    bool hasProfileImage(const String &uuid);
    // Ids of all profiles with an image, from one directory scan instead of a probe per profile.
    std::vector<String> listProfileImages();
    // Reads and validates a profile image; returns its RGB565 pixels in PSRAM (caller frees) or nullptr.
    uint8_t *loadProfileImage(const String &uuid);
    bool selectProfile(const String &uuid);
    Profile &getSelectedProfile();
    bool loadSelectedProfile(Profile &outProfile);
    std::vector<String> getFavoritedProfiles(bool validate = false);

    bool addFavoritedProfile(String id); // false once MAX_FAVORITED_PROFILES are favorited
    void removeFavoritedProfile(String id);

  private:
    Profile selectedProfile{};
    PluginManager *_plugin_manager;
    Settings &_settings;
    fs::FS *_fs;
    String _dir;
    // The profile files as they are stored, by id. Opening and reading them all takes 1 to 2 s of flash access, which holds
    // up the other tasks: a web page asks for all of them. Only this class writes the files, so the copies stay right.
    using PsramText = std::basic_string<char, std::char_traits<char>, PsramStlAllocator<char>>;
    using FileTexts = std::map<PsramText, PsramText, std::less<>, PsramStlAllocator<std::pair<const PsramText, PsramText>>>;
    std::mutex _filesMutex; // guards the files, _texts and _ids; never held while an event is triggered
    FileTexts _texts;
    std::vector<String> _ids;    // empty: read the directory
    std::vector<String> _unread; // for readAhead(), main loop only

    bool ensureDirectory() const;
    std::vector<String> scanDirectory();
    bool readProfile(const String &uuid, JsonDocument &doc);
    bool writeProfileFile(const String &uuid, JsonDocument &doc);
    String profilePath(const String &uuid) const;
    void migrate(const std::vector<String> &existingProfiles);
    void ensureSystemProfiles();
};

#endif // PROFILEMANAGER_H
