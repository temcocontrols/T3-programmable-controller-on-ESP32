#include "unity.h"
#include "lvgl.h"
#include "ui_json_events.h"

extern lv_obj_t *ui_Checkbox2, *ui_Checkbox3;
extern lv_obj_t *ui_IPoct1, *ui_IPoct2, *ui_IPoct3, *ui_IPoct4;
extern lv_obj_t *ui_IPoct6, *ui_IPoct7, *ui_IPoct8, *ui_IPoct9;
extern lv_obj_t *ui_IPoct10, *ui_IPoct11, *ui_IPoct12, *ui_IPoct13;

void test_network_checkbox_bridge(void)
{
    static lv_obj_t objects[14];
    static lv_obj_t *tracked[14];
    lv_obj_t **slots[] = {
        &ui_Checkbox3, &ui_Checkbox2,
        &ui_IPoct1, &ui_IPoct2, &ui_IPoct3, &ui_IPoct4,
        &ui_IPoct6, &ui_IPoct7, &ui_IPoct8, &ui_IPoct9,
        &ui_IPoct10, &ui_IPoct11, &ui_IPoct12, &ui_IPoct13
    };
    lv_obj_t *previous[14];
    for (size_t i = 0; i < 14; i++) {
        previous[i] = *slots[i];
        tracked[i] = &objects[i];
        *slots[i] = tracked[i];
    }
    mock_lvgl_tracked_objects = tracked;
    mock_lvgl_tracked_count = 14;

    ui_json_event_fn dhcp = ui_json_events_lookup("Checkbox3");
    ui_json_event_fn static_ip = ui_json_events_lookup("Checkbox2");
    TEST_ASSERT_NOT_NULL(dhcp);
    TEST_ASSERT_NOT_NULL(static_ip);

    lv_event_t event = {LV_EVENT_VALUE_CHANGED, ui_Checkbox2};
    static_ip(&event);
    TEST_ASSERT_TRUE(objects[1].test_state & LV_STATE_CHECKED);
    TEST_ASSERT_FALSE(objects[0].test_state & LV_STATE_CHECKED);
    for (size_t i = 2; i < 14; i++) {
        TEST_ASSERT_TRUE(objects[i].test_flags & LV_OBJ_FLAG_CLICKABLE);
        TEST_ASSERT_EQUAL_INT(LV_OPA_COVER, objects[i].test_opa);
    }

    event.code = LV_EVENT_CLICKED;
    event.target = ui_Checkbox3;
    dhcp(&event);
    TEST_ASSERT_TRUE(objects[1].test_state & LV_STATE_CHECKED);

    event.code = LV_EVENT_VALUE_CHANGED;
    dhcp(&event);
    TEST_ASSERT_TRUE(objects[0].test_state & LV_STATE_CHECKED);
    TEST_ASSERT_FALSE(objects[1].test_state & LV_STATE_CHECKED);
    for (size_t i = 2; i < 14; i++) {
        TEST_ASSERT_FALSE(objects[i].test_flags & LV_OBJ_FLAG_CLICKABLE);
        TEST_ASSERT_EQUAL_INT(LV_OPA_40, objects[i].test_opa);
    }

    mock_lvgl_tracked_count = 0;
    mock_lvgl_tracked_objects = NULL;
    for (size_t i = 0; i < 14; i++) *slots[i] = previous[i];
}
