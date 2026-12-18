#ifndef DRINKS_REQUESTS_H
#define DRINKS_REQUESTS_H

#include <ArduinoJson.h>
#include <display/core/Controller.h>

// The web UI's drinks requests (#382), answered in `response`, which already carries the type and the request id:
//   req:drinks:list                  -> drinks, selected
//   req:drinks:save {drinks: [...]}  -> drinks, selected; error when the list is refused, and nothing changes
//   req:drinks:select {id}           -> selected; error when there is no such drink
inline void handleDrinksRequest(Controller *controller, JsonDocument &request, JsonDocument &response) {
    DrinkStore *store = controller->getDrinkStore();
    const String type = request["tp"].as<String>();
    if (store == nullptr) {
        response["error"] = F("Drinks unavailable");
        return;
    }
    if (type == "req:drinks:save") {
        std::vector<drinks::Drink> list;
        for (JsonObjectConst obj : request["drinks"].as<JsonArrayConst>())
            list.push_back(DrinkStore::fromJson(obj));
        const drinks::Error err = store->save(list);
        drinks::Drink selected;
        if (err != drinks::Error::None)
            response["error"] = drinks::errorText(err);
        else if (store->selected(selected))
            controller->selectDrink(selected.id); // its weight or profile may have changed
    } else if (type == "req:drinks:select") {
        if (!controller->selectDrink(request["id"] | ""))
            response["error"] = F("Drink not found");
    } else if (type != "req:drinks:list") {
        response["error"] = F("Unknown drinks request");
        return;
    }
    store->toJson(response.as<JsonObject>());
}

#endif // DRINKS_REQUESTS_H
