#ifndef DRINKS_ASSETS_H
#define DRINKS_ASSETS_H

#include <Drinks.h>
#include <lvgl.h>

// The drinks screens' fonts and icons, generated into assets/ by tools/gen_assets.py.
LV_FONT_DECLARE(drinks_font_number_190);
LV_FONT_DECLARE(drinks_font_number_96);
LV_FONT_DECLARE(drinks_font_clock_140);
LV_FONT_DECLARE(drinks_font_value_34);
LV_FONT_DECLARE(drinks_font_value_28);
LV_FONT_DECLARE(drinks_font_title_34);
LV_FONT_DECLARE(drinks_font_text_24);
LV_FONT_DECLARE(drinks_font_text_21);
LV_FONT_DECLARE(drinks_font_text_20);
LV_FONT_DECLARE(drinks_font_text_16);
LV_FONT_DECLARE(drinks_font_text_14);
LV_IMG_DECLARE(drinks_icon_espresso);
LV_IMG_DECLARE(drinks_icon_cup);
LV_IMG_DECLARE(drinks_icon_lungo);
LV_IMG_DECLARE(drinks_icon_latte);
LV_IMG_DECLARE(drinks_icon_cappuccino);
LV_IMG_DECLARE(drinks_icon_cortado);
LV_IMG_DECLARE(drinks_icon_mug);
LV_IMG_DECLARE(drinks_icon_takeaway);
LV_IMG_DECLARE(drinks_icon_americano);
LV_IMG_DECLARE(drinks_icon_bean);
LV_IMG_DECLARE(drinks_icon_puff);
LV_IMG_DECLARE(drinks_icon_puff_button);
LV_IMG_DECLARE(drinks_start_cup);
LV_IMG_DECLARE(drinks_icon_snow);     // cooling the boiler
LV_IMG_DECLARE(drinks_icon_wifi_off); // not on the home Wi-Fi

inline const lv_img_dsc_t *drinkIconImage(drinks::Icon icon) {
    switch (icon) {
    case drinks::Icon::Cup:
        return &drinks_icon_cup;
    case drinks::Icon::Lungo:
        return &drinks_icon_lungo;
    case drinks::Icon::Latte:
        return &drinks_icon_latte;
    case drinks::Icon::Cappuccino:
        return &drinks_icon_cappuccino;
    case drinks::Icon::Cortado:
        return &drinks_icon_cortado;
    case drinks::Icon::Mug:
        return &drinks_icon_mug;
    case drinks::Icon::Takeaway:
        return &drinks_icon_takeaway;
    case drinks::Icon::Americano:
        return &drinks_icon_americano;
    case drinks::Icon::Bean:
        return &drinks_icon_bean;
    default:
        return &drinks_icon_espresso;
    }
}

#endif // DRINKS_ASSETS_H
