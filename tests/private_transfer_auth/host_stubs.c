#include <string.h>
#include <stdint.h>
/* Link stand-ins for symbols the private-transfer cases under test do not call.
   Get_bip_len is implemented in host_identity.c. Save_Email_Setting is a no-op
   persistence hook; the handler copies mailbox bytes before calling it. */

void Save_Email_Setting(void) {}
void Save_MSV(void) {}
int add_network_point(void) { return 0; }
int add_remote_point(void) { return 0; }
int address_get_by_device(void) { return 0; }
unsigned char alarms[256];
unsigned char annual_routines[256];
unsigned char ar_dates[256];
unsigned char AVS[256];
unsigned char BIP_src_addr[256];
int check_graphic_element(void) { return 0; }
int check_output_priority_array(void) { return 0; }
int check_weekly_routines(void) { return 0; }
int clear_currnet_page(void) { return 0; }
int clear_pulse_counter(void) { return 0; }
int CO2_check_calibration(void) { return 0; }
unsigned char collision[256];
unsigned char com_rx[256];
unsigned char com_tx[256];
unsigned char control_groups[256];
unsigned char controllers[256];
int Count_IN_Object_Number(void) { return 0; }
int Count_OUT_Object_Number(void) { return 0; }
unsigned char count_suspend_mstp[256];
int Count_VAR_Object_Number(void) { return 0; }
int crc16(void) { return 0; }
unsigned char custom_tab[256];
int dealwithMonitor(void) { return 0; }
int dealwith_write_setting(void) { return 0; }
int Device_Object_Instance_Number(void) { return 0; }
unsigned char digi_units[256];
int dlmstp_get_broadcast_address(void) { return 0; }
int dlmstp_get_my_address(void) { return 0; }
int dlmstp_receive(void) { return 0; }
int dlmstp_send_pdu(void) { return 0; }
unsigned char extio_points[256];
unsigned char flag_mstp_source[256];
unsigned char flag_receive_netp[256];
unsigned char flag_receive_netp_temcovar[256];
unsigned char flag_receive_rmbp[256];
unsigned char flag_start_scan_mstp[256];
unsigned char flag_suspend_mstp[256];
unsigned char flash_trendlog_num[256];
unsigned char flash_trendlog_seg[256];
int Get_address_by_panel(void) { return 0; }
int get_current_time(void) { return 0; }
int Get_device_id_by_panel(void) { return 0; }
int get_net_point_value(void) { return 0; }
int get_point_value(void) { return 0; }
int Get_RTC_by_timestamp(void) { return 0; }
unsigned char group_data_new[256];
int handler_ccov_notification(void) { return 0; }
int handler_cov_subscribe(void) { return 0; }
int handler_get_event_information(void) { return 0; }
int handler_i_am_add(void) { return 0; }
int handler_read_property(void) { return 0; }
int handler_read_property_multiple(void) { return 0; }
int handler_read_range(void) { return 0; }
int handler_timesync(void) { return 0; }
int handler_timesync_utc(void) { return 0; }
int handler_ucov_notification(void) { return 0; }
int handler_unrecognized_service(void) { return 0; }
int handler_who_has(void) { return 0; }
int handler_who_is(void) { return 0; }
int handler_write_property(void) { return 0; }
int handler_write_property_multiple(void) { return 0; }
unsigned char MISC_Info[256];
int monitor_init(void) { return 0; }
unsigned char monitors[256];
unsigned char MSTP_Flag[256];
unsigned char msv_data[256];
unsigned char network_points_list[256];
unsigned char number_of_network_points_bacnet[256];
unsigned char number_of_network_points_modbus[256];
unsigned char number_of_remote_points_bacnet[256];
unsigned char packet_error[256];
unsigned char Panel_Info[256];
unsigned char points_header[256];
int push_expansion_in_stack(void) { return 0; }
int push_expansion_out_stack(void) { return 0; }
int put_io_buf(void) { return 0; }
int put_net_point_value(void) { return 0; }
unsigned char pvars[256];
int ReadMonitor(void) { return 0; }
unsigned char remote_bacnet_index[256];
unsigned char remote_mstp_panel_index[256];
unsigned char remote_panel_db[256];
unsigned char remote_panel_num[256];
unsigned char remote_points_list[256];
int responseCmd(void) { return 0; }
int Rtc_Set(void) { return 0; }
int save_flash_trendlog_num(void) { return 0; }
unsigned char Send_bip_address[256];
int Send_I_Am(void) { return 0; }
int Send_MSTP_to_BIPsocket(void) { return 0; }
unsigned char Send_Private_Flag[256];
int Send_Read_Property_Request(void) { return 0; }
int Send_whois_to_mstp(void) { return 0; }
int Send_Write_Property_Request(void) { return 0; }
int Sync_Panel_Info(void) { return 0; }
unsigned char temcovar_panel[256];
unsigned char temcovar_panel_invoke[256];
unsigned char timeout[256];
unsigned char TransmitPacket[256];
unsigned char TransmitPacket_panel[256];
int tsm_free_all_invoke_id(void) { return 0; }
int tsm_next_free_invokeID(void) { return 0; }
int uart_send_string(void) { return 0; }
int udp_client_send(void) { return 0; }
unsigned char var_unit[256];
unsigned char weekly_routines[256];
int whois_decode_service_request(void) { return 0; }
unsigned char Write_Special[256];
unsigned char wr_time_on_off[256];
unsigned char wr_times[256];
