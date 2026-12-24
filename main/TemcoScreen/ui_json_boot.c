/* JSON-only UI boot. SquareLine screen constructors are not compiled.
 * Sentinel objects exist only so lv_UserPeram can still compare screen
 * pointers; the visible screens are built from DefaultScreens JSON. */
#include "ui.h"

static void sentinel(lv_obj_t **p)
{
    if (p && *p == NULL) {
        *p = lv_obj_create(NULL);
        if (*p) {
            lv_obj_remove_flag(*p, LV_OBJ_FLAG_SCROLLABLE);
        }
    }
}

void ui_init(void)
{
    lv_disp_t *dispp = lv_display_get_default();
    lv_theme_t *theme = lv_theme_default_init(dispp, lv_palette_main(LV_PALETTE_BLUE),
                                             lv_palette_main(LV_PALETTE_RED),
                                             true, LV_FONT_DEFAULT);
    lv_disp_set_theme(dispp, theme);

    sentinel(&ui_StartUpScreen);
    sentinel(&ui_HomeScreen);
    sentinel(&ui_MainMenu);
    sentinel(&ui_WifiConfig);
    sentinel(&ui_NetworkConfig);
    sentinel(&ui_Protocols);
    sentinel(&ui_Parameters);
    sentinel(&ui_Time);
    sentinel(&ui_ScheduleScreen);
    sentinel(&ui_ScheduleEditScreen);
    sentinel(&ui_HolidayCalenderScreen);
    sentinel(&ui_WireGuardScreen);
    sentinel(&ui_DdnsScreen);
    sentinel(&ui_IrBlaster);
    sentinel(&ui_IrSlotDetail);

    if (ui____initial_actions0 == NULL) {
        ui____initial_actions0 = lv_obj_create(NULL);
    }
}

void ui_destroy(void)
{
}
