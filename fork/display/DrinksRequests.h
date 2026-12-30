#ifndef DRINKS_REQUESTS_H
#define DRINKS_REQUESTS_H

#include <ArduinoJson.h>
#include <DrinksGrind.h>
#include <display/core/Controller.h>

// The web UI's drinks requests (#382), answered in `response`, which already carries the type and the request id:
//   req:drinks:list                       -> drinks, selected, rev, grindAvailable (a drink may then grind first)
//   req:drinks:save {drinks: [...], rev}  -> drinks, selected, rev; error when the list is refused, or rev is not the
//                                            list's now (changed elsewhere), and nothing changes
//   req:drinks:select {id}           -> selected; error when there is no such drink
inline void handleDrinksRequest(Controller *controller, JsonDocument &request, JsonDocument &response) {
    DrinkStore *store = controller->getDrinkStore();
    const String type = request["tp"].as<String>();
    if (store == nullptr) {
        response["error"] = F("Drinks unavailable");
        return;
    }
    if (type == "req:drinks:save") {
        if (!request["drinks"].is<JsonArrayConst>()) {
            response["error"] = drinks::errorText(drinks::Error::NoList); // never read as an empty list
            store->toJson(response.as<JsonObject>());
            return;
        }
        std::vector<drinks::Drink> list;
        for (JsonObjectConst obj : request["drinks"].as<JsonArrayConst>())
            list.push_back(DrinkStore::fromJson(obj));
        // Re-applied only while the machine brews the selected drink: a profile picked by hand since stays.
        drinks::Drink selected;
        const bool applied =
            store->selected(selected) && selected.profileId == controller->getProfileManager()->getSelectedProfile().id.c_str();
        const uint32_t base = request["rev"].is<uint32_t>() ? request["rev"].as<uint32_t>() : ~drinks::revision(store->list());
        const drinks::Error err = store->save(list, base);
        if (err != drinks::Error::None)
            response["error"] = drinks::errorText(err);
        else if (applied && store->selected(selected))
            controller->selectDrink(selected.id); // its weight or profile may have changed
    } else if (type == "req:drinks:select") {
        if (!controller->selectDrink(request["id"] | ""))
            response["error"] = F("Drink not found");
    } else if (type != "req:drinks:list") {
        response["error"] = F("Unknown drinks request");
        return;
    }
    store->toJson(response.as<JsonObject>());
    response["grindAvailable"] = drinks::grindAvailable(controller);
}

#endif // DRINKS_REQUESTS_H
