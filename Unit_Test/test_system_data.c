#include "unity.h"
#include "define.h"
#include "controls.h"
#include "bacnet.h"
#include "user_data.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// Extern definitions for user_data.c
extern int16_t find_local_point(Point *point);
extern int16_t find_remote_point(Point_Net *point);
extern int16_t find_network_point(Point_Net *point);
extern int16_t insert_local_point(Point *point, int16_t index);
extern int16_t insert_remote_point(Point_Net *point, int16_t index);
extern int16_t insert_network_point(Point_Net *point, int16_t index);
extern int16_t get_point_value(Point *point, int32_t *val_ptr);
extern int16_t put_point_value(Point *point, int32_t *val_ptr, int16_t aux, int16_t prog_op);
extern int16_t get_net_point_value(Point_Net *p, int32_t *val_ptr, uint8_t mode, uint8_t flag);
extern int16_t put_net_point_value(Point_Net *p, int32_t *val_ptr, int16_t aux, int16_t prog_op, uint8_t mode);

extern STR_REMOTE_PANEL_DB remote_panel_db[];
extern U8_T remote_panel_num;
extern U8_T panel_number;
extern Str_variable_point vars[];

extern uint16_t flash_trendlog_num[MAX_MONITORS * 2];
extern void save_flash_trendlog_num(void);
extern void save_TemcoAV_value(uint16_t index, uint32_t value);
extern const char *mock_nvs_blob_key;
extern const void *mock_nvs_blob_value;
extern size_t mock_nvs_blob_length;
extern const char *mock_saved_uint8_key;
extern uint8_t mock_saved_uint8_value;
extern unsigned int mock_saved_uint8_count;
extern unsigned int mock_save_point_info_count;

#if NEW_IO
extern Str_in_point inputs[];
extern Str_out_point outputs[];
extern void Flash_Inital(void);
extern void read_point_info(void);
extern uint8_t mock_partition_fill;
extern uint32_t mock_partition_data_offset;
extern const void *mock_partition_data;
extern size_t mock_partition_data_size;

void test_bound_io_defaults(void) {
    max_inputs = max_outputs = max_vars = 0;
    bacnet_io_buffers_bind();
    TEST_ASSERT_EQUAL_PTR(inputs, new_inputs);
    TEST_ASSERT_EQUAL_PTR(outputs, new_outputs);
    TEST_ASSERT_EQUAL_PTR(vars, new_vars);
    TEST_ASSERT_EQUAL_UINT8(1, inputs[MAX_INS - 1].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(1, outputs[0].range);
    TEST_ASSERT_EQUAL_UINT8(0, outputs[0].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(4, outputs[12].range);
    TEST_ASSERT_EQUAL_UINT8(1, outputs[12].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(1, vars[MAX_VARS - 1].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(2, vars[MAX_VARS - 1].unused);

    max_inputs = MAX_INS;
    max_outputs = MAX_OUTS;
    max_vars = MAX_VARS;
    Modbus.mini_type = MINI_TSTAT11;
    mock_partition_fill = 0xff;
    Flash_Inital();
    read_point_info();
    TEST_ASSERT_EQUAL_UINT8(Humidty, inputs[1].range);
    TEST_ASSERT_EQUAL_UINT8(CO2_PPM, inputs[2].range);
    TEST_ASSERT_EQUAL_UINT8(TVOC_PPB, inputs[3].range);
    TEST_ASSERT_EQUAL_UINT8(1, inputs[1].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(1, inputs[2].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(1, inputs[3].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(0, inputs[4].digital_analog);

    static Str_in_point saved_inputs[MAX_INS];
    memcpy(saved_inputs, inputs, sizeof(saved_inputs));
    saved_inputs[1].digital_analog = 0;
    saved_inputs[1].value = 1234;
    mock_partition_data_offset = MAX_OUTS * sizeof(Str_out_point);
    mock_partition_data = saved_inputs;
    mock_partition_data_size = sizeof(saved_inputs);
    bacnet_io_buffers_bind();
    read_point_info();
    TEST_ASSERT_EQUAL_UINT8(0, inputs[1].digital_analog);
    TEST_ASSERT_EQUAL_INT32(1234, inputs[1].value);
    mock_partition_data = NULL;
    mock_partition_fill = 0;

    inputs[1].digital_analog = 0;
    inputs[1].control = 0;
    bacnet_io_buffers_bind();
    TEST_ASSERT_EQUAL_UINT8(1, inputs[1].digital_analog);
    TEST_ASSERT_EQUAL_UINT8(1, inputs[1].control);
}
#endif

void test_firmware_revision_encoding(void) {
    TEST_ASSERT_GREATER_OR_EQUAL_UINT(6909, SOFTREV);
}

void test_bacnet_trendlog_blob_size(void) {
    mock_nvs_blob_key = NULL;
    mock_nvs_blob_value = NULL;
    mock_nvs_blob_length = 0;
    save_flash_trendlog_num();
    TEST_ASSERT_EQUAL_STRING("TRENDLOG_NUM", mock_nvs_blob_key);
    TEST_ASSERT_EQUAL_PTR(flash_trendlog_num, mock_nvs_blob_value);
    TEST_ASSERT_EQUAL_UINT(sizeof(flash_trendlog_num), mock_nvs_blob_length);
}

void test_bacnet_config_writes_do_not_save_points(void) {
    const char *keys[] = {"MODBUS_ID", "BAUD_RATE", "UART0_CONFIG"};
    for (uint16_t i = 0; i < 3; i++) {
        mock_saved_uint8_count = 0;
        mock_save_point_info_count = 0;
        save_TemcoAV_value(i, i + 1);
        TEST_ASSERT_EQUAL_UINT(1, mock_saved_uint8_count);
        TEST_ASSERT_EQUAL_STRING(keys[i], mock_saved_uint8_key);
        TEST_ASSERT_EQUAL_UINT8(i + 1, mock_saved_uint8_value);
        TEST_ASSERT_EQUAL_UINT(0, mock_save_point_info_count);
    }
}

void test_local_points_database(void) {
    Point p = {0};
    p.number = 3;
    p.point_type = OUT + 1; // E.g., Output

    // Test point insertion and lookup
    int16_t idx = insert_local_point(&p, -1);
    TEST_ASSERT_TRUE(idx >= 0);

    int16_t found_idx = find_local_point(&p);
    TEST_ASSERT_EQUAL_INT16(idx, found_idx);

    // Test writing and reading point value
    int32_t write_val = 1500; // E.g., value * 1000
    int16_t put_status = put_point_value(&p, &write_val, 0, 0);
    TEST_ASSERT_TRUE(put_status >= 0);

    int32_t read_val = 0;
    int16_t get_status = get_point_value(&p, &read_val);
    TEST_ASSERT_TRUE(get_status >= 0);
    TEST_ASSERT_EQUAL_INT32(1500, read_val);
}

void test_remote_and_network_points_database(void) {
    /* ── setup ── */
    panel_number = 12;

    remote_panel_db[0].panel     = 12;
    remote_panel_db[0].sub_id    = 12;
    remote_panel_db[0].device_id = 999;
    remote_panel_db[0].protocal  = BAC_IP_CLIENT;
    remote_panel_num = 1;

    /* ── remote point insert/lookup (no ARM_MINI needed) ── */
    Point_Net pn = {0};
    pn.number     = 5;
    pn.point_type = IN + 1;
    pn.panel      = 12;
    pn.sub_id     = 12;

    int16_t rem_idx = insert_remote_point(&pn, -1);
    TEST_ASSERT_TRUE(rem_idx >= 0);

    int16_t found_rem = find_remote_point(&pn);
    TEST_ASSERT_EQUAL_INT16(rem_idx, found_rem);

    /* ── network point insert/lookup (no ARM_MINI needed) ── */
    int16_t net_idx = insert_network_point(&pn, -1);
    TEST_ASSERT_TRUE(net_idx >= 0);

    int16_t found_net = find_network_point(&pn);
    TEST_ASSERT_EQUAL_INT16(net_idx, found_net);

    /* ── value read/write via local path (prog_op=1, panel==panel_number) ── */
    /* put_net_point_value routes to put_point_value for local points        */
    /* get_net_point_value routes to get_point_value for local points        */
    Point_Net local_pn = {0};
    local_pn.number     = 1;
    local_pn.point_type = VAR + 1;  /* VAR is simplest local type to mock   */
    local_pn.panel      = panel_number;
    local_pn.sub_id     = panel_number;
    vars[local_pn.number].auto_manual = 1;

    int32_t val = 420;
    int16_t put_status = put_net_point_value(&local_pn, &val, 0, 1, 0);
    TEST_ASSERT_TRUE(put_status >= 0);

    int32_t read_val = 0;
    int16_t get_status = get_net_point_value(&local_pn, &read_val, 0, 0);
    TEST_ASSERT_TRUE(get_status >= 0);
    TEST_ASSERT_EQUAL_INT32(420, read_val);
}