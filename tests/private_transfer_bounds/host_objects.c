/* Objects the private-transfer handler writes, at the sizes the firmware declares,
   plus symbols the receive path references and does not use for these requests.
   Function stand-ins below are only for calls that are not on the copy path.
   crc16 and checkdata are compiled from main/modbus.c by the test runner. */
#include <string.h>
#include "user_data.h"
#include "define.h"
#include "txbuf.h"
#include "bacdef.h"

STR_MODBUS Modbus;
Password_point passwords[MAX_PASSW];
Str_program_point programs[MAX_PRGS];
U8_T prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
Alarm_point alarms[MAX_ALARMS];
Units_element digi_units[MAX_DIG_UNIT];
Str_controller_point controllers[MAX_CONS];
Str_monitor_point monitors[MAX_MONITORS];
Control_group_point control_groups[MAX_GRPS];
Str_grp_element_new group_data_new;
Str_weekly_routine_point weekly_routines[MAX_WR];
Wr_one_day wr_times[MAX_WR][MAX_SCHEDULES_PER_WEEK];
Str_annual_routine_point annual_routines[MAX_AR];
U8_T ar_dates[MAX_AR][AR_DATES_SIZE];
U8_T wr_time_on_off[MAX_WR][MAX_SCHEDULES_PER_WEEK][8];
Str_table_point custom_tab[MAX_TBLS];
Str_variable_point vars[MAX_VARS];
POINTS_HEADER points_header[MAXREMOTEPOINTS];
NETWORK_POINTS network_points_list[MAXNETWORKPOINTS];
REMOTE_POINTS remote_points_list[MAXREMOTEPOINTS];
STR_REMOTE_PANEL_DB remote_panel_db[MAX_REMOTE_PANEL_NUMBER];
S8_T var_unit[MAX_VAR_UNIT][VAR_UNIT_SIZE];
Str_Extio_point extio_points[MAX_EXTIO];
multiple_struct msv_data[MAX_MSV][STR_MSV_MULTIPLE_COUNT];
Str_Email_point Email_Setting;
Str_MISC MISC_Info;
Str_Special Write_Special;
Str_Panel_Info Panel_Info;
Str_Setting_Info Setting_Info;
Mon_Data *Graphi_data;
U32_T flash_trendlog_num[MAX_MONITORS * 2];
uint16_t flash_trendlog_seg;
U32_T com_rx[3];
U32_T com_tx[3];
U16_T collision[3];
U16_T packet_error[3];
U16_T timeout[3];
U16_T Code_total_length;
uint8_t ChangeFlash;
uint16_t count_write_Flash;
int16_t Daylight_Saving_Time;
uint8_t flag_mstp_source;
uint8_t flag_suspend_mstp;
uint8_t count_suspend_mstp;
uint8_t Send_Private_Flag;
uint8_t TransmitPacket_panel;
uint8_t TransmitPacket[MAX_PDU];
uint8_t Send_bip_address[6];
uint8_t BIP_src_addr[6];
uint8_t *bip_Data;
uint16_t bip_len;
uint8_t AVS;
Byte number_of_network_points_bacnet;
Byte number_of_network_points_modbus;
Byte number_of_remote_points_bacnet;
uint8_t remote_panel_num;
uint8_t remote_bacnet_index;
uint8_t remote_mstp_panel_index;
uint8_t flag_receive_netp;
uint8_t flag_receive_netp_temcovar;
uint8_t flag_receive_rmbp;
uint8_t flag_start_scan_mstp;
uint8_t temcovar_panel;
uint8_t temcovar_panel_invoke;
Str_TemcoVar_point pvars[MAX_TEMCOVARS];
unsigned char Handler_Transmit_Buffer[3][MAX_PDU];

uint16_t Get_bip_len(void)
{
    return bip_len;
}
