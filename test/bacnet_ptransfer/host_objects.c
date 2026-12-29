/* Storage and side-effect stand-ins for symbols the private-transfer
 * handler references outside the read being tested. The read length,
 * the source selection, and the copy itself stay in ptransfer.c.
 */
#include <stdint.h>
#include <string.h>
#include "user_data.h"
#include "define.h"
#include "bacnet.h"

Password_point passwords[MAX_PASSW];
Str_table_point custom_tab[MAX_TBLS];
S8_T var_unit[MAX_VAR_UNIT][VAR_UNIT_SIZE];
Str_Extio_point extio_points[MAX_EXTIO];
multiple_struct msv_data[MAX_MSV][STR_MSV_MULTIPLE_COUNT];
Str_Email_point Email_Setting;
Str_TemcoVar_point pvars[MAX_TEMCOVARS];
U8_T prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
Str_program_point programs[MAX_PRGS];
Str_weekly_routine_point weekly_routines[MAX_WR];
Str_annual_routine_point annual_routines[MAX_AR];
U8_T ar_dates[MAX_AR][AR_DATES_SIZE];
Wr_one_day wr_times[MAX_WR][MAX_SCHEDULES_PER_WEEK];
U8_T wr_time_on_off[MAX_WR][MAX_SCHEDULES_PER_WEEK][8];
Str_controller_point controllers[MAX_CONS];
Str_monitor_point monitors[MAX_MONITORS];
Control_group_point control_groups[MAX_GRPS];
Str_grp_element_new group_data_new;
Alarm_point alarms[MAX_ALARMS];
Units_element digi_units[MAX_DIG_UNIT];
POINTS_HEADER points_header[MAXREMOTEPOINTS];
REMOTE_POINTS remote_points_list[MAXREMOTEPOINTS];
NETWORK_POINTS network_points_list[MAXNETWORKPOINTS];
STR_REMOTE_PANEL_DB remote_panel_db[MAX_REMOTE_PANEL_NUMBER];
Str_Panel_Info Panel_Info;
Str_Setting_Info Setting_Info;
Str_MISC MISC_Info;
Str_Special Write_Special;
STR_MODBUS Modbus;
Mon_Data *Graphi_data;
S16_T timezone;
uint8_t Daylight_Saving_Time;
U16_T Code_total_length;
uint8_t ChangeFlash;
uint16_t count_write_Flash;
U32_T com_rx[3];
U32_T com_tx[3];
U16_T collision[3];
U16_T packet_error[3];
U16_T timeout[3];
uint32_t flash_trendlog_num[MAX_MONITORS * 2];
uint16_t flash_trendlog_seg;
U8_T Send_bip_address[6];
uint8_t Send_Private_Flag;
U8_T flag_mstp_source;
uint8_t flag_receive_netp;
uint8_t flag_receive_netp_temcovar;
uint8_t flag_receive_rmbp;
uint8_t flag_start_scan_mstp;
uint8_t temcovar_panel;
uint8_t temcovar_panel_invoke;
U8_T remote_bacnet_index;
U8_T remote_mstp_panel_index;
uint8_t remote_panel_num;
uint8_t TransmitPacket[MAX_PDU];
uint8_t TransmitPacket_panel;
uint8_t AVS;
Byte number_of_network_points_bacnet;
Byte number_of_network_points_modbus;
Byte number_of_remote_points_bacnet;
uint8_t count_suspend_mstp;
uint8_t flag_suspend_mstp;

/* Captured by the test. Defined here so the handler links the real symbol. */
int host_response_sent;
int host_response_len;
uint8_t host_response[MAX_APDU];
int host_uart_len;

static void remember_response(BACNET_PRIVATE_TRANSFER_DATA *private_data)
{
	host_response_sent = 1;
	host_response_len = 0;
	if (!private_data || !private_data->serviceParameters)
		return;
	host_response_len = private_data->serviceParametersLen;
	if (host_response_len > 0 && host_response_len <= (int)sizeof(host_response))
		memcpy(host_response, private_data->serviceParameters, (size_t)host_response_len);
}

void Send_UnconfirmedPrivateTransfer(
	BACNET_ADDRESS *dest,
	BACNET_PRIVATE_TRANSFER_DATA *private_data,
	uint8_t protocal)
{
	(void)dest;
	(void)protocal;
	remember_response(private_data);
}

int Send_ConfirmedPrivateTransfer(
	BACNET_ADDRESS *dest,
	BACNET_PRIVATE_TRANSFER_DATA *private_data,
	uint8_t protocal)
{
	(void)dest;
	(void)protocal;
	remember_response(private_data);
	return 0;
}

void uart_send_string(U8_T *p, U16_T length, U8_T port)
{
	(void)p;
	(void)port;
	host_uart_len = length;
}

U16_T crc16(U8_T *p, U8_T length)
{
	(void)p;
	(void)length;
	return 0;
}

void responseCmd(uint8 type, uint8 *pData)
{
	(void)type;
	(void)pData;
}

S16_T get_point_value(Point *point, S32_T *val_ptr)
{
	(void)point;
	if (val_ptr)
		*val_ptr = 0;
	return 0;
}

U32_T get_current_time(void)
{
	return 0;
}

void Sync_Panel_Info(void) {}

uint16_t get_network_number(void)
{
	return 0;
}

unsigned char Handler_Transmit_Buffer[3][MAX_PDU];
