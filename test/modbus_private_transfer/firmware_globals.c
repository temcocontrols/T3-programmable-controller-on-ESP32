/* Definitions for objects the private-transfer handler already references.
 * Shapes come from the firmware headers. The test does not replace the handler.
 */
#include "user_data.h"

uint8_t ChangeFlash;
uint16_t count_write_Flash;
Mon_Data *Graphi_data;
uint8_t AVS;

Alarm_point alarms[MAX_ALARMS];
Str_annual_routine_point annual_routines[MAX_AR];
U8_T ar_dates[MAX_AR][AR_DATES_SIZE];
U16_T Code_total_length;
U16_T collision[3];
U32_T com_rx[3];
U32_T com_tx[3];
Control_group_point control_groups[MAX_GRPS];
Str_controller_point controllers[MAX_CONS];
Str_table_point custom_tab[MAX_TBLS];
uint8_t Daylight_Saving_Time;
Units_element digi_units[MAX_DIG_UNIT];
Str_Email_point Email_Setting;
Str_Extio_point extio_points[MAX_EXTIO];
uint32_t flash_trendlog_num[MAX_MONITORS * 2];
uint16_t flash_trendlog_seg;
Str_grp_element_new group_data_new;
Str_MISC MISC_Info;
Str_monitor_point monitors[MAX_MONITORS];
multiple_struct msv_data[MAX_MSV][STR_MSV_MULTIPLE_COUNT];
U16_T packet_error[3];
Str_Panel_Info Panel_Info;
Password_point passwords[MAX_PASSW];
POINTS_HEADER points_header[MAXREMOTEPOINTS];
U8_T prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
Str_program_point programs[MAX_PRGS];
Str_TemcoVar_point pvars[MAX_TEMCOVARS];
REMOTE_POINTS remote_points_list[MAXREMOTEPOINTS];
STR_REMOTE_PANEL_DB remote_panel_db[MAX_REMOTE_PANEL_NUMBER];
U8_T remote_panel_num;
Str_Setting_Info Setting_Info;
U16_T timeout[3];
int16_t timezone;
S8_T var_unit[MAX_VAR_UNIT][VAR_UNIT_SIZE];
Str_weekly_routine_point weekly_routines[MAX_WR];
Str_Special Write_Special;
U8_T wr_time_on_off[MAX_WR][MAX_SCHEDULES_PER_WEEK][8];
Wr_one_day wr_times[MAX_WR][MAX_SCHEDULES_PER_WEEK];

Str_in_point *new_inputs;
Str_out_point *new_outputs;
Str_variable_point *new_vars;
U8_T max_inputs;
U8_T max_outputs;
U8_T max_vars;

uint8_t flag_mstp_source;
uint8_t flag_receive_netp;
uint8_t flag_receive_netp_temcovar;
uint8_t flag_receive_rmbp;
uint8_t flag_start_scan_mstp;
uint8_t Send_Private_Flag;
U8_T Send_bip_address[6];
uint8_t temcovar_panel;
uint8_t temcovar_panel_invoke;
U8_T remote_bacnet_index;
U8_T remote_mstp_panel_index;
Byte number_of_network_points_bacnet;
Byte number_of_network_points_modbus;
Byte number_of_remote_points_bacnet;
NETWORK_POINTS network_points_list[MAXNETWORKPOINTS];
uint8_t TransmitPacket_panel;
