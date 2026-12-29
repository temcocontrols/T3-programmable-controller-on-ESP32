/*####COPYRIGHTBEGIN####
 -------------------------------------------
 Copyright (C) 2009 Steve Karg

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to:
 The Free Software Foundation, Inc.
 59 Temple Place - Suite 330
 Boston, MA  02111-1307, USA.

 As a special exception, if other files instantiate templates or
 use macros or inline functions from this file, or you compile
 this file and link it with other works to produce a work based
 on this file, this file does not by itself cause the resulting
 work to be covered by the GNU General Public License. However
 the source code for this file must still be made available in
 accordance with section (3) of the GNU General Public License.

 This exception does not invalidate any other reasons why a work
 based on this file might be covered by the GNU General Public
 License.
 -------------------------------------------
####COPYRIGHTEND####*/



#include <stdint.h>
#include <stddef.h>
#include <string.h>


// for temoc private application
#include "bacnet.h"
#include "bac_point.h"
//#include "clock.h"
//#include "rs485.h"
#include "user_data.h"
#include "define.h"
//#include "scan.h"
//#include "define.h"
#include "stdlib.h"
//#include "sntpc.h"
//#include "flash.h"
#include "esp_err.h"

void debug_info(char *string);
extern STR_MODBUS Modbus;
void Send_Time_Sync_To_Network(void);
void Get_RTC_by_timestamp(U32_T timestamp,/*TimeInfo *tt,*/UN_Time* Rtc,U8_T source);
UN_Time Rtc2;
//extern 	TimeInfo t;
U32_T get_current_timestamp(void);
void uart_send_string(U8_T *p, U16_T length,U8_T port);
//U8_T AlarmSync(uint8_t add_delete,uint8_t index,char *mes,uint8_t panel);

/*extern U8_T rec_mstp_index; // response packets form
extern U8_T send_mstp_index;
extern EXT_RAM_ATTR STR_SEND_BUF mstp_bac_buf[10];*/
void Send_MSTP_to_BIPsocket(uint8_t * buf,uint16_t len);
extern uint32_t flash_trendlog_num[MAX_MONITORS * 2];
extern uint16_t flash_trendlog_seg;
extern uint16_t current_page;
extern U8_T Send_bip_address[6];
U8_T Get_address_by_panel(uint8 panel,U8_T *addr);
void udp_client_send(uint16 time);
void clear_pulse_counter(uint8_t i);
void CO2_check_calibration(uint8_t i);
/** @file ptransfer.c  Encode/Decode Private Transfer data */
/* 
	handler roution for private transfer
	created by chelsea
*/
uint8_t invokeid_mstp = 0;
void check_SD_PnP(void);
void clear_currnet_page(void);
void save_flash_trendlog_num(void);
void Save_Email_Setting(void);
void Save_MSV(void);

#if ARM_TSTAT_WIFI 
U16_T Test[50];
void Check_Pulse_Counter(void);
#endif

#if 1// BAC_PRIVATE


#ifndef MAX_CODE_SIZE 
#define MAX_CODE_SIZE 10200
#endif

extern esp_err_t save_point_info(uint8_t point_type);

extern U32_T  com_rx[3];
extern U32_T  com_tx[3];
extern U16_T  collision[3];  // id collision
extern U16_T  packet_error[3];  // bautrate not match
extern U16_T  timeout[3];

void dealwith_write_setting(Str_Setting_Info * ptr);

//extern uint8_t flag_load_prg;
//extern uint8_t count_load_prg;

//U8_T    	    	far		prg_code[MAX_PRGS][CODE_ELEMENT * MAX_CODE];


uint8_t invoke_id;

uint8_t header_len;
uint16_t transfer_len;

/* Largest read payload: leaves room in a MAX_APDU buffer for the private
 * header or the 14-byte modbus header plus CRC. */
#define PRIVATE_READ_MAX_LEN	500

void TCP_IP_Init(void);
void update_timers( void );

U8_T far MSTP_Send_buffer[600];
U16_T MSTP_buffer_len;

STR_MSTP_REV_HEADER far MSTP_Rec_Header;
U8_T far MSTP_Rec_buffer[600];
U8_T MSTP_Write_OK;
U8_T  MSTP_Transfer_OK;
U8_T  MSTP_Transfer_Len;

extern uint8_t ChangeFlash;
extern uint16_t count_write_Flash;

U8_T flag_writing_code;
U8_T count_wring_code;
U8_T check_whehter_running_code(void)
{
	if(flag_writing_code)  // ����дcode
	{
		if(count_wring_code-- > 0)
			return 0;
		else
			flag_writing_code = 0;
	}
	return 1;
}


#if 1//(ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
//#include "tcpip.h"
//extern xTaskHandle xHandler_Output;
//extern xTaskHandle Handle_Scan;
extern int16_t  timezone;
extern uint8_t  Daylight_Saving_Time;

extern uint8_t write_page_en[26];

//void responseCmd(U8_T type,U8_T* pData);
void udpate_zone_table(uint8 i);
U16_T crc16(U8_T *p, U8_T length);

void responseCmd(uint8 type,uint8* pData);
U8_T 	far bacnet_to_modbus[300];
void Get_Pkt_Bac_to_Modbus(Str_user_data_header * header)
{  
	uint8_t buf[300];
	uint16_t len = 0;
	uint16_t crc_check = 0; 
	//  for read command
	buf[0] = Modbus.address;
	if(header->command == READ_BACNET_TO_MDOBUS)
	{
		buf[1] = 0x03;
		buf[4] = header->entitysize >> 8;		//0x00;
		buf[5] = (U8_T)(header->entitysize);   	// len		
		len = 6;
	}
	else if(header->command == WRITE_BACNET_TO_MDOBUS)
	{
		if(header->total_length > sizeof(bacnet_to_modbus) + 7 ||
			header->total_length + 2 > sizeof(buf))
			return;
		if(header->total_length - 7 > 2) // muti-write
		{
			buf[1] = 0x10;
			buf[4] = (header->entitysize) >> 8;		//0x00;
			buf[5] = (U8_T)(header->entitysize);   	// len	
			buf[6] = header->total_length - 7;
			memcpy(&buf[7],bacnet_to_modbus,header->total_length - 7);
			len = header->total_length;
		}
		else
		{
			buf[1] = 0x06;
			buf[4] = bacnet_to_modbus[0];
			buf[5] = bacnet_to_modbus[1];
			len = 6;
		}
	}
	
	buf[2] = header->point_end_instance;  // high_byte(start_addr)
	buf[3] = header->point_start_instance;		// low_byte(start_addr)
	crc_check = crc16(buf, len);
	buf[len] = (crc_check >> 8);
	buf[len + 1] = (U8_T)(crc_check);	
	responseCmd(4/*BAC_TO_MODBUS*/,buf);	// get bacnet_to_modbus

}

/* Bind ptr to obj[idx] and record how many bytes of obj remain from there. */
#define PT_BIND_ELEM(obj, idx) do { \
	if((size_t)(idx) < sizeof(obj) / sizeof((obj)[0])) { \
		ptr = (uint8_t *)&(obj)[idx]; \
		dst_avail = sizeof(obj) - (size_t)(idx) * sizeof((obj)[0]); \
	} } while(0)

#define PT_BIND_WHOLE(obj) do { \
	ptr = (uint8_t *)&(obj); \
	dst_avail = sizeof(obj); \
	} while(0)

/* Bytes of the IN/OUT/VAR entries start..end, or 0 unless put_io_buf maps every
   one of them to consecutive entries of its table (it returns a scratch entry
   for an index past the table). */
static size_t pt_io_avail(Point_type_equate type, uint8_t start, uint8_t end)
{
	Str_points_ptr first;
	Str_points_ptr last;
	size_t n;
	if(start > end)
		return 0;
	n = (size_t)(end - start);
	first = put_io_buf(type, start);
	last = put_io_buf(type, end);
	if(type == IN)
	{
#if !NEW_IO
		if(end >= MAX_INS) return 0;
#endif
		if(first.pin == NULL || last.pin != first.pin + n) return 0;
		return (n + 1) * sizeof(Str_in_point);
	}
	if(type == OUT)
	{
#if !NEW_IO
		if(end >= MAX_OUTS) return 0;
#endif
		if(first.pout == NULL || last.pout != first.pout + n) return 0;
		return (n + 1) * sizeof(Str_out_point);
	}
#if !NEW_IO
	if(end >= MAX_VARS) return 0;
#endif
	if(first.pvar == NULL || last.pvar != first.pvar + n) return 0;
	return (n + 1) * sizeof(Str_variable_point);
}


#endif



void change_panel_number_in_code(U8_T old, U8_T new_panel)
{
	U8_T i;
	U16_T j;
	U8_T changed = 0;

	// change panel number in program
	for( i = 0; i < MAX_PRGS; i++ )
	{
		if( (programs[i].real_byte) > 0)
		{
			for(j = 0;j < (programs[i].real_byte);j++)
			{
				if(prg_code[i][j] == 0x9e)	// REMOTE_POINT_PRG
				{
					U8_T point_type;
					// it is not in 9D x x x x , 9e x VAR panel x network
					point_type = (prg_code[i][j + 2] & 0x1f) + (prg_code[i][j + 5] & 0x60);
					if(j > 4 && (prg_code[i][j - 1] != 0x9d) && (prg_code[i][j - 2] != 0x9d) \
					&& (prg_code[i][j - 3] != 0x9d) && (prg_code[i][j - 4] != 0x9d)	\
					&& (
					(point_type == VAR + 1) ||
					((point_type >= MB_COIL_REG + 1) && (point_type <= BAC_BO + 1)) ||
					((point_type >= MB_HOLDING_FLOAT_ABCD + 1) && (point_type <= MB_HOLDING_FLOAT_DCBA + 1)) ||
					((point_type >= MB_INPUT_FLOAT_ABCD + 1) && (point_type <= MB_INPUT_FLOAT_DCBA + 1))
					)
					&& (prg_code[i][j + 3] == old) \
					// old panel number
					//&& (prg_code[i][j + 5] == Setting_Info.reg.network_number) 
					)
					{
						prg_code[i][j + 3] = new_panel;
						changed = 1;
					}
						
				}
			}
		}
	}

	
	// change panel number in monitor
	for( i = 0; i < MAX_MONITORS; i++ )
	{
		for( j = 0; j < MAX_POINTS_IN_MONITOR; j++ )
		{
			if(monitors[i].inputs[j].panel == old)
			{
				monitors[i].inputs[j].panel = new_panel;
				if(monitors[i].inputs[j].sub_id == old)
					monitors[i].inputs[j].sub_id = new_panel;
				changed = 1;
			}
		}  
	}
	
	// change panel number in graphic
	if(Setting_Info.reg.webview_json_flash != 2)
	{
		for( i = 0; i < MAX_ELEMENTS; i++ )
		{
			if(group_data_new.old_item[i].reg.nMain_Panel == old)
			{
				group_data_new.old_item[i].reg.nMain_Panel = new_panel;
				if(group_data_new.old_item[i].reg.nSub_Panel == old)
					group_data_new.old_item[i].reg.nSub_Panel = new_panel;
				changed = 1;
			}
		}
	}
	
	
	if(changed)	{
#if (ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
		//write_page_en[15] = 1;
#endif
		//Flash_Write_Mass();	// write into flash now
	}

}

void change_panel_number_in_trendlog(U8_T old, U8_T new_panel)
{
	U8_T i;
	U16_T j;
	U8_T changed = 0;

	// change panel number in program
	for( i = 0; i < MAX_PRGS; i++ )
	{
		if( (programs[i].real_byte) > 0)
		{
			for(j = 0;j < (programs[i].real_byte);j++)
			{
				if(prg_code[i][j] == 0x9e)	// REMOTE_POINT_PRG
				{
					U8_T point_type;
					// it is not in 9D x x x x , 9e x VAR panel x network
					point_type = (prg_code[i][j + 2] & 0x1f) + (prg_code[i][j + 5] & 0x60);
					
					if(j > 4 && (prg_code[i][j - 1] != 0x9d) && (prg_code[i][j - 2] != 0x9d) \
					&& (prg_code[i][j - 3] != 0x9d) && (prg_code[i][j - 4] != 0x9d)	\
					&& (
					(point_type == VAR + 1) ||
					((point_type >= MB_COIL_REG + 1) && (point_type <= BAC_BO + 1)) ||
					((point_type >= MB_HOLDING_FLOAT_ABCD + 1) && (point_type <= MB_HOLDING_FLOAT_DCBA + 1)) ||
					((point_type >= MB_INPUT_FLOAT_ABCD + 1) && (point_type <= MB_INPUT_FLOAT_DCBA + 1))
					)
					&& (prg_code[i][j + 3] == old) \
					// old panel number
					//&& (prg_code[i][j + 5] == Setting_Info.reg.network_number) 
					)
					{
						prg_code[i][j + 3] = new_panel;
						changed = 1;
					}
						
				}
			}
		}
	}

	
	// change panel number in monitor
	for( i = 0; i < MAX_MONITORS; i++ )
	{
		for( j = 0; j < MAX_POINTS_IN_MONITOR; j++ )
		{
			if(monitors[i].inputs[j].panel == old)
			{
				monitors[i].inputs[j].panel = new_panel;
				if(monitors[i].inputs[j].sub_id == old)
					monitors[i].inputs[j].sub_id = new_panel;
				changed = 1;
			}
		}  
	}
	
	// change panel number in graphic
	if(Setting_Info.reg.webview_json_flash != 2)
	{
		for( i = 0; i < MAX_ELEMENTS; i++ )
		{
			if(group_data_new.old_item[i].reg.nMain_Panel == old)
			{
				group_data_new.old_item[i].reg.nMain_Panel = new_panel;
				if(group_data_new.old_item[i].reg.nSub_Panel == old)
					group_data_new.old_item[i].reg.nSub_Panel = new_panel;
				changed = 1;
			}
		}
	}
	
	if(changed)	{
#if (ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
		//write_page_en[15] = 1;
#endif
		//Flash_Write_Mass();	// write into flash now
	}

}



extern U8_T flag_mstp_source;




#if 1//(ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )

uint8_t Send_Mstp(uint8_t flag,uint8_t * type)
{
	uint8_t len = 0;

	if(flag == 2)  // transfer pdu, BIP TO MSTP
	{
		Send_Private_Flag = 0;
		*type = 4;
		return MSTP_Transfer_Len;
	}
	if(flag == 3)  // read slave mstp device
	{ 
		Send_Private_Flag = 0;
		*type = 5;
		
		return MSTP_Transfer_Len;			
	}
	if(flag == 4)  // write slave mstp device
	{ 
		Send_Private_Flag = 0;
		*type = 6;
		
		return MSTP_Transfer_Len;			
	}
	if(flag == 1)  
	{ // get panel info, pro		memset(&Handler_Transmit_Buffer[0][0],0,MAX_PDU);

		Send_Private_Flag = 0;
		
//		GetPrivateData(MSTP_Rec_Header.device_id,MSTP_Rec_Header.subcmd,
//			MSTP_Rec_Header.start,MSTP_Rec_Header.end ,MSTP_Rec_Header.entitysize,BAC_MSTP);
		
		if(MSTP_Rec_Header.subcmd < 100) // read command, length is same
			len = 22; // MSTP_Rec_Header.total_length + 10;  MSTP_Rec_Header.total_length is only header, it is 12
		else  
			len = 10 + MSTP_Rec_Header.total_length;
		*type = 3;

		return len;			
	}
	return 0;
}

uint8_t count_hold_on_bip_to_mstp;  // ��yabe����T3000������ڷ���ʱ����Ҫ��д������豸
int 	usleep (uint32_t __useconds);
// BIP TO MSTP
void Transfer_Bip_To_Mstp_pdu( uint8_t * pdu,uint16_t pdu_len)
{

	U8_T i;
	U8_T start = 0;
	U8_T count = 0;
	if(pdu_len < 7) 
		return;
	
	if(pdu[10] == 0x12) // T3000 reading tstat by private transfer command
	{
		count_hold_on_bip_to_mstp = 10;		
	}
	else
	{
		if(count_hold_on_bip_to_mstp > 0)		
		{	
			return;
		}
	}
	
	MSTP_Transfer_Len = pdu_len + 4;
	TransmitPacket_panel = pdu[5];
	TransmitPacket[0] = pdu[0];
	TransmitPacket[1] = 0x0c;
	TransmitPacket[2] = (U8_T)(Modbus.mstp_network >> 8);
	TransmitPacket[3] = Modbus.mstp_network;
	TransmitPacket[4] = 0x06;
	TransmitPacket[5] = Modbus.ip_addr[0];
	TransmitPacket[6] = Modbus.ip_addr[1];
	TransmitPacket[7] = Modbus.ip_addr[2];
	TransmitPacket[8] = Modbus.ip_addr[3];
	TransmitPacket[9] = 0xba;
	TransmitPacket[10] = 0xc0;	
	

	flag_mstp_source = 1;   // T3000 or BIP client
	
	while(Send_Private_Flag != 0 && count++ < 5)
	{
		usleep(500000);		
	}
	//Send_Private_Flag = 0;  //?????????????
	if(Send_Private_Flag == 0)
	{
		Send_Private_Flag = 2; 		
		// source is bip client,if it is private 
		memcpy(&TransmitPacket[11],&pdu[7],pdu_len - 7);
	}
	
}

void Transfer_Mstp_To_Bip_pdu(uint8_t src,uint8_t * pdu,uint16_t pdu_len)
{

	MSTP_Send_buffer[0] = 0x81;
	MSTP_Send_buffer[1] = 0x0a;
	MSTP_Send_buffer[2] = (uint8_t)((pdu_len - 2) >> 8);
	MSTP_Send_buffer[3] = (uint8_t)(pdu_len - 2);
	MSTP_Send_buffer[4] = pdu[0]; // version
	MSTP_Send_buffer[5] = 0x08; // control
	MSTP_Send_buffer[6] = pdu[2];  // mstp network
	MSTP_Send_buffer[7] = pdu[3];
	MSTP_Send_buffer[8] = 0x01; // mac layer length;
	MSTP_Send_buffer[9] = src; //  SADR
	memcpy(&MSTP_Send_buffer[10],&pdu[12],pdu_len - 12);

	Send_MSTP_to_BIPsocket(MSTP_Send_buffer,pdu_len - 2);
	
}


S8_T get_rbp_index_by_invoke_id(uint8_t invokeid)
{
	uint8_t i = 0;
	if(invokeid == 0) 
		return -1;
	for(i = 0;i < number_of_remote_points_bacnet;i++)
	{
		if(invokeid == remote_points_list[i].invoked_id)
			return i;
	}
	
	return -1;
	
}


int get_netpoint_index_by_invoke_id(uint8_t invokeid)
{
	uint8_t i = 0;

	if(invokeid == 0) 
		return -1;

	for(i = 0;i < number_of_network_points_bacnet;i++)
	{
		if(invokeid == network_points_list[i].invoked_id)
		{
			return i;
		}
	}
	return -1;	
}


int get_netpoint_index_by_invoke_id_modbus(uint8_t invokeid)
{
	uint8_t i = 0;
	if(invokeid == 0) 
		return -1;
	for(i = 0;i < number_of_network_points_modbus;i++)
	{
		if(invokeid == network_points_list[i].invoked_id)
		{
			return i;
		}
	}
	
	return -1;
	
}

#endif

// add by chelsea
 // response from MSTP device
void Handler_Complex_Ack(
    uint8_t * apdu,
    int apdu_len,      /* total length of the apdu */
    uint8_t protocal)
{
	float val_ptr = 0;
//	uint8_t index;
	U8_T invokeid_bip = 0;
	int network_point_index = 0;
//	U8_T far remote_bacnet_index;	
	
	if(protocal == BAC_MSTP)
	{
		if(flag_mstp_source == 1) // source is BIP client, T3000 or yabe or other panel...
		{ // it is for BIP TO MSTP, need transfer to BIP cilent
// BIP TO MSTP
			MSTP_Send_buffer[0] = 0x81;
			MSTP_Send_buffer[1] = 0x0a;
			MSTP_Send_buffer[2] = (uint8_t)((apdu_len + 6) >> 8);
			MSTP_Send_buffer[3] = (uint8_t)(apdu_len + 6);
			MSTP_Send_buffer[4] = 0x01;
			MSTP_Send_buffer[5] = 0x00;
			memcpy(&MSTP_Send_buffer[6],apdu,apdu_len);
	
			Send_MSTP_to_BIPsocket(MSTP_Send_buffer,apdu_len + 6);

    /* since object property == object_id, decode the application data using
       the appropriate decode function */
		}
		else if(flag_mstp_source == 2)
		{ //  packet's source is from T3-BB,dont need transfer to BIP client

			if(apdu[1] == invokeid_mstp && invokeid_mstp >= 0)
			{
				flag_receive_rmbp	= 1;	
//				BACNET_DEVICE_OBJECT_PROPERTY_REFERENCE value;
//				bacapp_decode_context_device_obj_property_ref(apdu,0,&value);
//				apdu[11] = 0xac;
//				decode_context_real(&apdu[11], 10, &val_ptr);	
				if(apdu[2] == 0x12)  // ptransfer
				{// only for temoc private bac_to_modbus 
					uint8 vendorid_len;
					if(apdu[3] == 0x0a)
						vendorid_len = 1;
					else // 0x09
						vendorid_len = 0;
/*
30 49 12 09 00 19 00 
2e 
65 1b 
14 00 5e 00 00 0a 00 
00 9d 00 00 00 01 00 00 00 4d 00 00 00 10 00 09 00 03 00 00 
2f
*/
					if(apdu[12 + vendorid_len] == READ_BACNET_TO_MDOBUS)
					{// temco private bacnet to modbus
						uint8_t len;
						uint16_t reg;
						len = apdu[10 + vendorid_len];
						reg = apdu[13 + vendorid_len] * 256 + apdu[14 + vendorid_len];

						if(len == apdu[15 + vendorid_len] * 2)
						{
							if(len == 0x14)  // read reg0-10, get sn and product_model
							{
								remote_panel_db[remote_mstp_panel_index].sn =
									apdu[18 + vendorid_len] + ((U16_T)apdu[20 + vendorid_len] << 8) + ((U32_T)apdu[22 + vendorid_len] << 16) + ((U32_T)apdu[24 + vendorid_len] << 24);
								remote_panel_db[remote_mstp_panel_index].product_model = apdu[32 + vendorid_len];
							}
							else //
							{
								val_ptr = (float)((U32_T)(apdu[17 + vendorid_len] << 24) + (U32_T)(apdu[18 + vendorid_len] << 16) +
											(U16_T)(apdu[19 + vendorid_len] << 8) + apdu[20 + vendorid_len]) / 1000;
								add_remote_point(remote_points_list[remote_bacnet_index].tb.RP_bacnet.panel,
								remote_points_list[remote_bacnet_index].tb.RP_bacnet.object +
								(U8_T)((remote_points_list[remote_bacnet_index].tb.RP_bacnet.instance & 0xff00) >> 3),
								0,
								remote_points_list[remote_bacnet_index].tb.RP_bacnet.instance & 0xff,
								val_ptr * 1000,3,0);
							}
						}
					}
				}
				else
				{
					if(apdu[11] == 0x44) // decode real
					{
						apdu[11] = 0xac;
						decode_context_real(&apdu[11], 10, &val_ptr);	
					}
					else if(apdu[11] == 0x91)  // decode ON/OFF
					{
						val_ptr = apdu[12];					
					}	

					add_remote_point(remote_points_list[remote_bacnet_index].tb.RP_bacnet.panel,
					remote_points_list[remote_bacnet_index].tb.RP_bacnet.object + 
					(U8_T)((remote_points_list[remote_bacnet_index].tb.RP_bacnet.instance & 0xff00) >> 3),
					0,
					remote_points_list[remote_bacnet_index].tb.RP_bacnet.instance & 0xff,
					val_ptr * 1000,2,0);

				}
				
			}
		}
			
		flag_mstp_source = 0;
	}
#if 1//NETWORK
	else if(protocal == BAC_IP || protocal == BAC_IP_CLIENT)
	{
// response from ptranfer reading
// check invoke_id	
		uint8 vendorid_len;
		vendorid_len = apdu[4];
		invokeid_bip = apdu[1];
		
		network_point_index = get_netpoint_index_by_invoke_id(invokeid_bip);
		if(network_point_index != -1)
		{
			uint8 vendorid_len;
			vendorid_len = apdu[4];
			
			flag_receive_netp = 1;
			if(apdu[11] == 0x44) // decode real
			{
				apdu[11] = 0xac;
				decode_context_real(&apdu[11], 10, &val_ptr);	
			}
			else if(apdu[11] == 0x91)  // decode ON/OFF
			{
				val_ptr = apdu[12];
			}	
			else 
			{ // temco private bacnet to modbus
				uint8_t vendorid_len = 0;
				if(apdu[3] == 0x0a)
					vendorid_len = 1;
				else // 0x09
					vendorid_len = 0;

				if(apdu[12 + vendorid_len] == READ_BACNET_TO_MDOBUS)
				{
					uint8_t len;
					uint16_t reg;
					len = apdu[10 + vendorid_len];
					reg = apdu[13 + vendorid_len] * 256 + apdu[14 + vendorid_len];
					if(len == apdu[15 + vendorid_len] * 2)
					{
						val_ptr = (float)((U32_T)(apdu[17 + vendorid_len] << 24) + (U32_T)(apdu[18 + vendorid_len] << 16) +
						(U16_T)(apdu[19 + vendorid_len] << 8) + apdu[20 + vendorid_len]) / 1000;
					}
				}
				else
				{
					return;
				}
			}
			add_network_point( network_points_list[(U8_T)network_point_index].point.panel,\
			network_points_list[(U8_T)network_point_index].point.sub_id,\
			network_points_list[(U8_T)network_point_index].point.point_type - 1,\
			network_points_list[(U8_T)network_point_index].point.number + 1,\
			val_ptr * 1000,\
			2,0);


		}
		else
		{// PROPRIETARY_BACNET_OBJECT_TYPE panel number
			//char index;
			//index = get_rbp_index_by_invoke_id(remote_panel_db[0].device_id);
// read VARX or REGX	
			if(temcovar_panel_invoke == invokeid_bip)
			{
				if(apdu[11] == 0x44) // decode real
				{
					apdu[11] = 0xac;
					decode_context_real(&apdu[11], 10, &val_ptr);	
					flag_receive_netp_temcovar = 1;
					temcovar_panel = val_ptr;
				}
			}
		}
		
	}
#endif
}


int local_ProcessPTA(	BACNET_PRIVATE_TRANSFER_DATA * dat, U8_T * index)
{
	int iLen = 0;   /* Index to current location in data */
	int tag_len = 0;
	uint8_t tag_number;
	uint32_t len_value_type;
	BACNET_OCTET_STRING far Temp_CS;
	int command_type;
	
	iLen = 0;
	/* Error code is returned for read and write operations */

	tag_len =  decode_tag_number_and_value(&dat->serviceParameters[iLen],   &tag_number, &len_value_type);
	iLen += tag_len;

	if (tag_number != BACNET_APPLICATION_TAG_OCTET_STRING) 
	{
		/* if (tag_number != BACNET_APPLICATION_TAG_UNSIGNED_INT) {*/
		return 0;
	}

	decode_octet_string(&dat->serviceParameters[iLen], len_value_type,&Temp_CS);
	command_type = Temp_CS.value[2];	
	if(command_type == GET_PANEL_INFO)
	{
		*index = Temp_CS.value[4];	
	}
  return command_type;

}


uint8_t Get_panel_by_deviceid(uint16_t deviceid)
{
	U8_T i;
	for(i = 0;i < remote_panel_num;i++)
	{
		if(deviceid == remote_panel_db[i].device_id)
			return remote_panel_db[i].panel;
	}
	return 0;
}

U8_T Get_current_panel(void)
{
	U8_T i;
	for(i = 0;i < remote_panel_num;i++)
	{
		if(MSTP_Rec_Header.device_id == remote_panel_db[i].device_id)
			return remote_panel_db[i].panel;
	}
	return 0;
}


void handler_conf_private_trans_ack(
    uint8_t * service_request,
    uint16_t service_len,
    uint8_t * apdu,
    int apdu_len,
		uint8_t protocal	)
{

    BACNET_PRIVATE_TRANSFER_DATA far dat;
    int len;
	  U8_T command;
	  U8_T index;
//	 bool each_end_flag = false;
/*
 * Note:
 * We currently don't look at the source address and service data
 * but we probably should to verify that the ack is oneit is what
 * we were expecting. But this is just to silence some compiler
 * warnings from Borland.
 */
//	src = src;
//	service_data = service_data;

	len = 0;
	len = ptransfer_decode_service_request(service_request, service_len, &dat);        /* Same decode for ack as for service request! */
		
	command = local_ProcessPTA(&dat,&index);

	if(dat.serviceParametersLen == 0)  // write cmd response 0
	{		
		MSTP_Write_OK = 1;
	}
 if(dat.serviceParametersLen < 500)
 {

	 memcpy(&MSTP_Send_buffer[0],dat.serviceParameters,dat.serviceParametersLen);
	 MSTP_buffer_len = dat.serviceParametersLen;
	 
	if(command == GET_PANEL_INFO)
	{
		/*Str_Panel_Info *ptr;
		U8_T remote_i;
		U32_T device_id = 0;
		

		//device_id = ptr->reg.instance * 65536L + ptr->reg.instance_hi; ?????????????
	
		
		ptr = (Str_Panel_Info *)&MSTP_Send_buffer[9];
		
		// get remote_index by device_id
		
		if(Get_remote_index_by_device_id(device_id,&remote_i) != -1)
		{
			remote_panel_db[remote_i].sub_id = ptr->reg.modbus_addr;
			remote_panel_db[remote_i].product_model = ptr->reg.product_type;
			remote_panel_db[remote_i].sn =  ptr->reg.serial_num[0] + (U16_T)(ptr->reg.serial_num[1] << 8)
					+ (U32_T)(ptr->reg.serial_num[2] << 16) + (U32_T)(ptr->reg.serial_num[3] << 24);
			remote_panel_db[remote_i].panel = ptr->reg.panel_number;	
		
			remote_panel_db[remote_i].device_id = device_id;
			
		
		}*/
	}
	else
	{	
		Handler_Complex_Ack(apdu,apdu_len,protocal);
	}
	 
 }
 else
 {
	MSTP_buffer_len = 0;
 }

}


#if 1// (ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
#define MODBUS_VAR_FIRST   8092
#define MODBUS_INPUT_FIRST	7484
#define MODBUS_OUTPUT_FIRST	7100
uint16_t get_reg_from_list(uint8_t type,uint8_t index,uint8_t * len)
{
	uint16_t reg = 0;
	switch (type)
	{
		case VAR + 1:
			reg = MODBUS_VAR_FIRST + 2 * index;
			break;
		case IN + 1:
			reg = MODBUS_INPUT_FIRST + 2 * index;
			break;
		case OUT + 1:
			reg = MODBUS_OUTPUT_FIRST + 2 * index;
			break;
		
		default:
		break;
	}
	*len = 2;
	return reg;
}
U32_T Get_device_id_by_panel(uint8 panel,uint8 sub_id,uint8_t protocal);
extern uint8_t flag_start_scan_mstp;
int WriteRemotePoint(uint8_t object_type,uint32_t object_instance,uint8_t panel,uint8_t sub_id,float value,uint8_t protocal)
{
	uint32 deviceid;
	uint8_t invoke_id = 0;
//	U8_T invokeid_bip;
//	U8_T invokeid_mstp;
	BACNET_APPLICATION_DATA_VALUE val;

	deviceid = Get_device_id_by_panel(panel,sub_id,protocal);
	if(deviceid > 0)	
	{	
		if(protocal == BAC_MSTP)
		{
			//if(Modbus.com_config[2] == 9/*BACNET_MASTER*/ || Modbus.com_config[0] == 9/*BACNET_MASTER*/)
			if(Modbus.mstp_master == 1 || flag_start_scan_mstp == 1)
			{
//				if(cSemaphoreTake(sem_mstp, 200) == 1)
				if(count_hold_on_bip_to_mstp > 0)									
					return -1;
				
				{			
					flag_mstp_source = 2;    // T3-CONTROLLER
					Send_Private_Flag = 4;   // send normal bacnet packet
					TransmitPacket_panel = sub_id;
//				val.tag = BACNET_APPLICATION_TAG_REAL;
//				val.context_specific = 0;
//				val.context_tag = 4;
//				val.next = 0;	
//				val.type.Real = value;
					//invokeid_mstp =
					Send_Write_Property_Request(deviceid,object_type,object_instance,PROP_PRESENT_VALUE,&val,0,value,BACNET_ARRAY_ALL,protocal);
				}
				
//				cSemaphoreGive(sem_mstp);	
				return 1;//invokeid_mstp;
			}
		}

		else if(protocal == BAC_IP_CLIENT)
		{
			Get_address_by_panel(panel,Send_bip_address);

			invoke_id = Send_Write_Property_Request(deviceid,object_type,object_instance,PROP_PRESENT_VALUE,&val,0,value,BACNET_ARRAY_ALL,protocal);

			if(invoke_id >= 0)
				udp_client_send(5);

			return invoke_id;
		}

	}
	return -1;

}



// get standard bacnet points, AV, AI , AO ...
/*
	type -> ANALOG_VALUE_OBJECT, ANALOG_INPUT,OBJECT ...
	
	protoal -> 1. mstp  (	remote device is mstp device)	
			-> 2. bip 	(	network decive is bacnet device)

*/
int GetRemotePoint(uint8_t object_type,uint32_t object_instance,uint8_t panel,uint8_t sub_id,uint8_t protocal)
{
	uint32 deviceid;
	U8_T invokeid_bip;
//	U8_T invokeid_mstp;
	invokeid_bip = -1;
#if 1
	deviceid = Get_device_id_by_panel(panel,sub_id,protocal);

	if(deviceid > 0)
	{	
		if(protocal == BAC_MSTP)
		{
			if(count_hold_on_bip_to_mstp > 0)		
			{				
					return -1;
			}
			flag_mstp_source = 2;   // T3-CONTROLLER
			Send_Private_Flag = 3;   // send normal bacnet packet
			TransmitPacket_panel = sub_id;
			if(object_type == VAR + 1 || object_type == IN + 1 || object_type == OUT + 1)
			{
				uint16_t databuf[10];
				uint16_t reg;
				uint8_t len;
				reg = get_reg_from_list(object_type,object_instance,&len);				
				invokeid_mstp = GetPrivateBacnetToModbusData(deviceid,reg,len,databuf,BAC_MSTP);
			}
			else  // standard object type
			{
				if(object_type == BAC_AV + 1)								object_type	= OBJECT_ANALOG_VALUE;
				else if(object_type == BAC_AI + 1)							object_type = OBJECT_ANALOG_INPUT;
				else if(object_type == BAC_AO + 1)							object_type = OBJECT_ANALOG_OUTPUT;
				else if(object_type == BAC_BO + 1)							object_type = OBJECT_BINARY_OUTPUT;
				else if(object_type == BAC_BV + 1)							object_type = OBJECT_BINARY_VALUE;
				else if(object_type == BAC_BI + 1)							object_type = OBJECT_BINARY_INPUT;
				else if(object_type == BAC_MSV + 1)							object_type = OBJECT_MULTI_STATE_VALUE;
				else
					object_type = 0xff;  // invalid
				if(object_type < 0xff)
				{
					invokeid_mstp = Send_Read_Property_Request(deviceid,object_type,object_instance,PROP_PRESENT_VALUE,0,protocal);
				}
			}
			return invokeid_mstp;
		}

		else if(protocal == BAC_IP_CLIENT)
		{
			Get_address_by_panel(panel,Send_bip_address);
			if(object_type == VAR + 1 || object_type == IN + 1 || object_type == OUT + 1)
			{
				uint16_t databuf[10];
				uint16_t reg;
				uint8_t len;
				reg = get_reg_from_list(object_type,object_instance,&len);
				invokeid_bip = GetPrivateBacnetToModbusData(deviceid,reg,len,databuf,BAC_IP_CLIENT);
			}
			else if(object_type == BAC_AV + 1)
			{
				invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_ANALOG_VALUE,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
			}
			else if(object_type == BAC_AI + 1)
			{
				invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_ANALOG_INPUT,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
			}			
			else if((object_type == BAC_AO + 1) || ((object_type == OUT + 1) ))
			{
				if(object_type == BAC_AO + 1)
					invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_ANALOG_OUTPUT,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
				else
				{
					//invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_ANALOG_OUTPUT,object_instance - max_dos/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
				}
			}
			else if((object_type == BAC_BO + 1) || ((object_type == OUT + 1) ))
			{
				invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_BINARY_OUTPUT,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
			}
			else	if(object_type == BAC_BV + 1)
			{
				invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_BINARY_VALUE,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
			}
			else if(object_type == BAC_BI + 1)
			{
				invokeid_bip = Send_Read_Property_Request(deviceid,OBJECT_BINARY_INPUT,object_instance/* + 1*/,PROP_PRESENT_VALUE,0,protocal);
			}
			return invokeid_bip;
		}

	}
#endif
	return -1;
}



/*
Author: Fance
Get  Private  Bacnet  To  ModbusData
//????????bacnet????modbus ??????
*/
/************************************************************************/

typedef struct
{
    uint16_t start_add;
    uint16_t nlength;
    uint16_t org_start_add;
    uint16_t org_nlength;  
    uint16_t ndata[400];
}Str_modbus_reg;

typedef struct
{
    uint16_t  		total_length;        /*	total length to be received or sent	*/
    uint8_t		command;
    uint16_t    start_reg;            //??????
    uint16_t		nlength;          //?????

}Str_bacnet_to_modbus_header;

Str_modbus_reg bacnet_to_modbus_struct; 

int GetPrivateBacnetToModbusData(uint32_t deviceid, uint16_t start_reg, int16_t readlength, uint16_t *data_out,uint8_t protocal)
{
    int n_ret = 0;

    uint8_t apdu[50] = { 0 };
    uint8_t test_value[50] = { 0 };
    int apdu_len = 0;
    int private_data_len = 0;
    unsigned max_apdu = 0;
    BACNET_APPLICATION_DATA_VALUE data_value = { 0 };
    BACNET_PRIVATE_TRANSFER_DATA private_data = { 0 };
    bool status = false;
//		char SendBuffer[1000];
 //   char * temp_buffer = SendBuffer;
    Str_bacnet_to_modbus_header private_data_chunk;
    int HEADER_LENGTH = USER_DATA_HEADER_LEN;
    BACNET_ADDRESS dest = { 0 };
	int i;
	
	bacnet_to_modbus_struct.org_nlength = readlength;
    bacnet_to_modbus_struct.org_start_add = start_reg;
		
    private_data.vendorID = 148;//BACNET_VENDOR_ID;
    private_data.serviceNumber = 1;


    HEADER_LENGTH = USER_DATA_HEADER_LEN;
    private_data_chunk.total_length = USER_DATA_HEADER_LEN;
    private_data_chunk.command = READ_BACNET_TO_MDOBUS;
    private_data_chunk.start_reg = start_reg; // ??
    private_data_chunk.nlength = readlength;
    transfer_len = 0;
    status = bacapp_parse_application_data(BACNET_APPLICATION_TAG_OCTET_STRING, (char *)&private_data_chunk, &data_value);

    private_data_len = bacapp_encode_application_data(&test_value[0], &data_value);
    private_data.serviceParameters = &test_value[0];
    private_data.serviceParametersLen = private_data_len;

    status = address_get_by_device(deviceid, &max_apdu, &dest);
    if (status)
    { 
        return Send_ConfirmedPrivateTransfer(&dest, &private_data,BAC_IP_CLIENT);
    }

    return -7;
}



int WritePrivateBacnetToModbusData(uint32_t deviceid, int16_t start_reg, uint16_t writelength, uint32_t data_in)
{
    uint8_t temp_data[50];
    int n_ret = 0;


    uint8_t apdu[50] = { 0 };
    uint8_t test_value[50] = { 0 };
    int apdu_len = 0;
    int private_data_len = 0;
    unsigned int max_apdu = 0;
    BACNET_APPLICATION_DATA_VALUE data_value = { 0 };
    BACNET_PRIVATE_TRANSFER_DATA private_data = { 0 };
    bool status = false;
    char SendBuffer[50];
    char * temp_buffer = SendBuffer;
    int HEADER_LENGTH = USER_DATA_HEADER_LEN;
		int i;
    BACNET_ADDRESS dest = { 0 };
		Str_bacnet_to_modbus_header private_data_chunk;
    if ((writelength == 0) || (writelength > 128))
        return -4; //????;

    memset(temp_data, 0, 50);

    private_data.vendorID = 148;//BACNET_VENDOR_ID;
    private_data.serviceNumber = 1;

    header_len = USER_DATA_HEADER_LEN;
    private_data_chunk.total_length = USER_DATA_HEADER_LEN + writelength*2;
    private_data_chunk.command = WRITE_BACNET_TO_MDOBUS;
    private_data_chunk.start_reg = start_reg; // ??
    private_data_chunk.nlength = writelength;

    transfer_len =  writelength * 2;
		memcpy(SendBuffer, &private_data_chunk, USER_DATA_HEADER_LEN);
    memcpy(temp_data, &data_in, writelength * 2);
		
// only for write value
		{
			uint8_t temp[4];
			temp[0] = temp_data[3];
			temp[1] = temp_data[2];
			temp[2] = temp_data[1];
			temp[3] = temp_data[0];
			
			memcpy(temp_data,temp,4);

		}

		memcpy(SendBuffer + USER_DATA_HEADER_LEN, &temp_data, writelength * 2);


    status = bacapp_parse_application_data(BACNET_APPLICATION_TAG_OCTET_STRING, (char *)&SendBuffer, &data_value);

    private_data_len = bacapp_encode_application_data(&test_value[0], &data_value);
    private_data.serviceParameters = &test_value[0];
    private_data.serviceParametersLen = private_data_len;
#if 0//!(ARM_TSTAT_WIFI )
		Send_bip_Flag = 1;
		count_send_bip = 0;
		Send_bip_count = MAX_RETRY_SEND_BIP;	
#endif
    status = address_get_by_device(deviceid, &max_apdu, &dest);
    if (status)
    {
		    return Send_ConfirmedPrivateTransfer(&dest, &private_data,BAC_IP_CLIENT);
			
    }
    else
        return -2;


}


int Send_Ptransfer_to_Sub(U8_T *p, U16_T length,U8_T port)
{	
	Str_user_data_header head;
	BACNET_PRIVATE_TRANSFER_DATA private_data = { 0 };
	BACNET_APPLICATION_DATA_VALUE data_value = { 0 };
	uint8_t far test_value[MAX_APDU] = { 0 };
	bool status = false;
	int private_data_len = 0;	
	BACNET_ADDRESS dest;
	uint8_t far temp[500];
	int i = 0;  /* counter */

	private_data.vendorID = 148;//BACNET_VENDOR_ID;
	private_data.serviceNumber = 1;	
	
	if(p[0] == 0x10)  // multi-write
	{
		head.total_length = length - 9 + 7;
		head.command = 194;
		head.point_start_instance = p[2];
		head.point_end_instance = p[3];
		head.entitysize = 1;
		
		memcpy(&temp[0],&head,sizeof(Str_user_data_header));  // size of structrue of header is 7
		memcpy(&temp[7],&p[7],p[6]);
	}
	else if(p[0] == 0x03 && length == 8)
	{
		head.total_length = 7;
		head.command = 94;
		head.point_start_instance = p[2];
		head.point_end_instance = p[3];
		head.entitysize = 1;
		memcpy(&temp[0],&head,sizeof(Str_user_data_header));  // size of structrue of header is 7
	}
	else if(p[0] == 0x06 && length == 8)
	{
		head.total_length = 9;
		head.command = 194;
		head.point_start_instance = p[2];
		head.point_end_instance = p[3];
		head.entitysize = 1;
		
		memcpy(&temp[0],&head,sizeof(Str_user_data_header));  // size of structrue of header is 7
		memcpy(&temp[7],&p[4],2);
	}
	
	
	header_len = USER_DATA_HEADER_LEN;	
	transfer_len = head.total_length;
	status = bacapp_parse_application_data(BACNET_APPLICATION_TAG_OCTET_STRING,(char *)&temp, &data_value);
	private_data_len = bacapp_encode_application_data(&test_value[0], &data_value);
	private_data.serviceParameters = &test_value[0];
	private_data.serviceParametersLen = private_data_len;


	dest.mac_len = 1;
	dest.mac[0] = p[0];  // sub id
	dest.net = 0;        /* local only, no routing */
	dest.len = 0;
	for (i = 0; i < MAX_MAC_LEN; i++) {
			dest.adr[i] = 0;
	}
	

	if(count_hold_on_bip_to_mstp > 0)									
		return -1;
	flag_mstp_source = 2;   // T3-CONTROLLER
	Send_Private_Flag = 3;   // send normal bacnet packet
	TransmitPacket_panel = p[0];

	return Send_ConfirmedPrivateTransfer(&dest,&private_data,BAC_MSTP);
}


#endif

/* Private-transfer sessions.
   When the username feature is enabled (en_username == 2), writes and reads of
   the account or mailbox tables require a session token obtained with
   PT_LOGIN_COMMAND. The token is appended to the request octet string directly
   after total_length bytes and is only valid from the address that logged in.
   Password fields are never returned. */
#define PT_LOGIN_COMMAND      44
#define PT_TOKEN_LEN          8
#define PT_MAX_SESSIONS       4
#define PT_LOGIN_NAME_LEN     16
#define PT_LOGIN_PASSWORD_LEN 9

typedef struct
{
	uint8_t valid;
	uint8_t access_level;
	uint8_t token[PT_TOKEN_LEN];
	BACNET_ADDRESS addr;
} Str_pt_session;

static Str_pt_session pt_sessions[PT_MAX_SESSIONS];
static uint8_t pt_next_session;

#ifdef ESP_PLATFORM
uint32_t esp_random(void);
#define pt_random32() esp_random()
#else
#define pt_random32() ((uint32_t)rand())
#endif

static uint8_t pt_username_enabled(void)
{
	return (Modbus.en_username == 2) || (Setting_Info.reg.en_username == 2);
}

static uint8_t pt_equal_ct(const uint8_t *a, const uint8_t *b, uint16_t n)
{
	uint8_t diff = 0;
	uint16_t i;
	for(i = 0; i < n; i++)
		diff |= (uint8_t)(a[i] ^ b[i]);
	return diff == 0;
}

static uint8_t pt_same_address(const BACNET_ADDRESS *a, const BACNET_ADDRESS *b)
{
	if(a == NULL || b == NULL)
		return 0;
	if(a->mac_len != b->mac_len || a->net != b->net || a->len != b->len)
		return 0;
	if(a->mac_len > MAX_MAC_LEN || a->len > MAX_MAC_LEN)
		return 0;
	if(memcmp(a->mac, b->mac, a->mac_len) != 0)
		return 0;
	if(memcmp(a->adr, b->adr, a->len) != 0)
		return 0;
	return 1;
}

static uint8_t pt_command_needs_session(uint8_t command)
{
	if(command > 100)
		return 1;
	return (command == READUSER_T3000) || (command == READ_EMAIL_ALARM);
}

static uint8_t pt_session_valid(BACNET_ADDRESS *src, const BACNET_OCTET_STRING *cs, uint16_t total_length)
{
	uint8_t i;
	const uint8_t *token;

	if(src == NULL || cs == NULL)
		return 0;
	if(total_length > MAX_APDU || (size_t)cs->length < (size_t)total_length + PT_TOKEN_LEN)
		return 0;
	token = &cs->value[total_length];
	for(i = 0; i < PT_MAX_SESSIONS; i++)
	{
		if(pt_sessions[i].valid && pt_same_address(&pt_sessions[i].addr, src)
			&& pt_equal_ct(pt_sessions[i].token, token, PT_TOKEN_LEN))
			return 1;
	}
	return 0;
}

/* Returns the account's access level, or 0xffff if the credentials do not match. */
static uint16_t pt_login(BACNET_ADDRESS *src, const uint8_t *name, const uint8_t *password, uint8_t *token_out)
{
	uint8_t i;
	uint8_t match = MAX_PASSW;
	Str_pt_session *s;
	uint32_t r;

	if(src == NULL)
		return 0xffff;
	for(i = 0; i < MAX_PASSW; i++)
	{
		if(passwords[i].name[0] == 0)
			continue;
		if(strncmp((const char *)passwords[i].name, (const char *)name, PT_LOGIN_NAME_LEN) != 0)
			continue;
		if(passwords[i].password[0] == 0)
			continue;
		if(pt_equal_ct((const uint8_t *)passwords[i].password, password, PT_LOGIN_PASSWORD_LEN))
		{
			match = i;
			break;
		}
	}
	if(match >= MAX_PASSW)
		return 0xffff;

	for(i = 0; i < PT_MAX_SESSIONS; i++)
	{
		if(pt_sessions[i].valid && pt_same_address(&pt_sessions[i].addr, src))
			break;
	}
	if(i >= PT_MAX_SESSIONS)
	{
		i = pt_next_session;
		pt_next_session = (uint8_t)((pt_next_session + 1) % PT_MAX_SESSIONS);
	}
	s = &pt_sessions[i];
	memset(s, 0, sizeof(*s));
	memcpy(&s->addr, src, sizeof(BACNET_ADDRESS));
	for(i = 0; i < PT_TOKEN_LEN; i += 4)
	{
		r = pt_random32();
		memcpy(&s->token[i], &r, 4);
	}
	s->access_level = (uint8_t)passwords[match].access_level;
	s->valid = 1;
	memcpy(token_out, s->token, PT_TOKEN_LEN);
	return s->access_level;
}

/* Zero every password byte in a copy of passwords[] (from record `first`)
   or of Email_Setting, whatever the requested entity size. */
static void pt_mask_secrets(uint8_t command, uint8_t first, uint8_t *dst, uint16_t len)
{
	uint16_t i;
	size_t off;

	if(command == READUSER_T3000)
	{
		for(i = 0; i < len; i++)
		{
			off = ((size_t)first * sizeof(Password_point) + i) % sizeof(Password_point);
			if(off >= offsetof(Password_point, password)
				&& off < offsetof(Password_point, password) + sizeof(((Password_point *)0)->password))
				dst[i] = 0;
		}
	}
	else if(command == READ_EMAIL_ALARM)
	{
		for(i = 0; i < len; i++)
		{
			off = (size_t)((uint8_t *)&Email_Setting.reg.password[0] - (uint8_t *)&Email_Setting);
			if(i >= off && i < off + sizeof(Email_Setting.reg.password))
				dst[i] = 0;
		}
	}
}

void handler_private_transfer( 	
	uint8_t * apdu,
  unsigned apdu_len,
	BACNET_ADDRESS * src,uint8_t protocal)/*,
    BACNET_PRIVATE_TRANSFER_DATA * private_data */ 
{
    BACNET_APPLICATION_DATA_VALUE data_value = { 0 };
    BACNET_APPLICATION_DATA_VALUE rec_data_value = { 0 };
    BACNET_PRIVATE_TRANSFER_DATA private_data = { 0 };
    BACNET_PRIVATE_TRANSFER_DATA rec_data = { 0 };
		Str_user_data_header	private_header = { 0 };	
		BACNET_OCTET_STRING Temp_CS;	
		uint8_t* ptr = NULL;
		size_t dst_avail = 0;
		uint8_t test_value[MAX_APDU] = { 0 };
		int len = 0;
		int private_data_len = 0;
		int property_len = 0;
		//    BACNET_NPDU_DATA npdu_data;
		int bytes_sent = 0;
		bool status = false;
		uint8_t temp[MAX_APDU] = {0};
		uint8_t command = 0;
		uint8_t packet_index = 0;
		uint8_t flag_write_pic;
		
		uint8_t flag_read_monitor = 0;
		uint8_t delay_write_setting;
		Str_points_ptr sptr;
	 U8_T j;

	 int iLen;   /* Index to current location in data */
   int tag_len;
	 uint8_t tag_number;
	 uint32_t len_value_type;
//   decode ptransfer
		delay_write_setting = 0;
		Temp_CS.length = 0;
		
		if(protocal < 0xa0)  // mstp or bip
		{
			len = ptransfer_decode_apdu(&apdu[0], apdu_len, &invoke_id, &rec_data);
			iLen = 0;
		//ok	
				/* Error code is returned for read and write operations */

			tag_len =
					decode_tag_number_and_value(&rec_data.serviceParameters[iLen],
					&tag_number, &len_value_type);
			iLen += tag_len;

			if(tag_number != BACNET_APPLICATION_TAG_OCTET_STRING ||
				len_value_type > (uint32_t)(rec_data.serviceParametersLen - iLen) ||
				decode_octet_string(&rec_data.serviceParameters[iLen], len_value_type,&Temp_CS) != (int)len_value_type)
				return;
			private_data.vendorID =  rec_data.vendorID;
			private_data.serviceNumber = rec_data.serviceNumber;
		}
		else  // TEMCO modbus private
		{	
			unsigned private_len;

			// apdu_len is the number of bytes received; the body starts at byte 7
			if(apdu_len < 9)
				return;
			private_len = apdu[7] + apdu[8] * 256;
			if(private_len < USER_DATA_HEADER_LEN
				|| private_len > apdu_len - 7
				|| private_len > MAX_OCTET_STRING_BYTES)
				return;

			memcpy(&Temp_CS.value[0],&apdu[7],private_len);
			Temp_CS.length = private_len;
			
		}

		 //bacapp_decode_application_data(rec_data.serviceParameters,
		 //    rec_data.serviceParametersLen, &rec_data_value);	
		command = Temp_CS.value[2];		
		if( command  == READMONITORDATA_T3000 || command  == UPDATEMEMMONITOR_T3000
			|| command == READPIC_T3000 || command == WRITEPIC_T3000)
		{
			 header_len = 26;//18;

			 Graphi_data->command = Temp_CS.value[2];
			 Graphi_data->index = Temp_CS.value[3];	  // monitor table index			 
			 Graphi_data->sample_type = Temp_CS.value[4];  // 1 - an 0 - digital

			 memcpy(Graphi_data->comm_arg.string,&Temp_CS.value[5],4);  // size oldest_time most_recent_time
			 memcpy(Graphi_data->comm_arg.string + 4,&Temp_CS.value[9],4);
			 memcpy(Graphi_data->comm_arg.string + 8,&Temp_CS.value[13],4);

			 Graphi_data->comm_arg.monupdate.size = (Graphi_data->comm_arg.monupdate.size);
			 Graphi_data->comm_arg.monupdate.most_recent_time = (Graphi_data->comm_arg.monupdate.most_recent_time);
			 Graphi_data->comm_arg.monupdate.oldest_time = (Graphi_data->comm_arg.monupdate.oldest_time);
		 
			 Graphi_data->special = Temp_CS.value[17];
			 Graphi_data->total_seg = Temp_CS.value[22] + ((U16_T)Temp_CS.value[23] << 8) + ((U32_T)Temp_CS.value[24] << 16) + ((U32_T)Temp_CS.value[25] << 24);
			 Graphi_data->seg_index = Temp_CS.value[18] + ((U16_T)Temp_CS.value[19] << 8) + ((U32_T)Temp_CS.value[20] << 16) + ((U32_T)Temp_CS.value[21] << 24);
		}
		else
		{
			private_header.total_length = Temp_CS.value[1] * 256 + Temp_CS.value[0];
			private_header.command = Temp_CS.value[2];
			private_header.point_start_instance = Temp_CS.value[3];
			private_header.point_end_instance = Temp_CS.value[4];
			
			private_header.entitysize = (U16_T)((Temp_CS.value[6] & 0x01)	<< 8)	+ Temp_CS.value[5];
		
			if(private_header.command == WRITEPROGRAMCODE_T3000 || private_header.command == READPROGRAMCODE_T3000)
			{  // the fisrt 7 bits is for code_packet_index;
				packet_index = (Temp_CS.value[6] & 0xfe) >> 1;
			}
			header_len = USER_DATA_HEADER_LEN;			
		}

	if(command == PT_LOGIN_COMMAND)
	{
		uint16_t level;
		uint8_t token[PT_TOKEN_LEN];

		if(protocal >= 0xa0 || private_header.total_length != USER_DATA_HEADER_LEN + PT_LOGIN_NAME_LEN + PT_LOGIN_PASSWORD_LEN
			|| Temp_CS.length < private_header.total_length)
			return;
		level = pt_login(src, &Temp_CS.value[USER_DATA_HEADER_LEN],
			&Temp_CS.value[USER_DATA_HEADER_LEN + PT_LOGIN_NAME_LEN], token);
		memset(Temp_CS.value, 0, sizeof(Temp_CS.value));
		if(level == 0xffff)
			return;
		transfer_len = 1 + PT_TOKEN_LEN;
		header_len = USER_DATA_HEADER_LEN;
		memset(temp, 0, sizeof(temp));
		temp[0] = (uint8_t)transfer_len;
		temp[1] = (uint8_t)(transfer_len >> 8);
		temp[2] = PT_LOGIN_COMMAND;
		temp[5] = (uint8_t)transfer_len;
		temp[header_len] = (uint8_t)level;
		memcpy(&temp[header_len + 1], token, PT_TOKEN_LEN);
		memset(token, 0, sizeof(token));
		status = bacapp_parse_application_data(BACNET_APPLICATION_TAG_OCTET_STRING, (char *)temp, &data_value);
		if(status == true)
		{
			memset(temp, 0, MAX_APDU);
			private_data_len = bacapp_encode_application_data(&temp[0], &data_value);
			private_data.serviceParameters = &temp[0];
			private_data.serviceParametersLen = private_data_len;
			len = uptransfer_encode_apdu(&apdu[0], &private_data);
			Send_UnconfirmedPrivateTransfer(src, &private_data, protocal);
		}
		return;
	}

	if(pt_username_enabled() && pt_command_needs_session(command))
	{
		if(protocal >= 0xa0 || !pt_session_valid(src, &Temp_CS, private_header.total_length))
			return;
	}

	if(command > 100)   // write command
	{
		transfer_len = 0;

		if(protocal < 0xa0)  // mstp or bip
		{}
		else
		{
			memcpy(&temp,&apdu[0],14);
		}

		if(command ==  WRITEPRGFLASH_COMMAND)   // other commad
		{		
			ChangeFlash = 3; // write it into flash now
		} 
		else
		{
			if((command != WRITETIME_COMMAND) && 
				(command != WRITE_SETTING))
			{
				ChangeFlash = 1;
				count_write_Flash = 0;			
			}

			switch(command)
			{
				case WRITE_BACNET_TO_MDOBUS:
					PT_BIND_WHOLE(bacnet_to_modbus);
					break;
				case WRITEINPUT_T3000:
					dst_avail = pt_io_avail(IN,private_header.point_start_instance,private_header.point_end_instance);
					if(dst_avail > 0)
					{
						sptr = put_io_buf(IN,private_header.point_start_instance);
						ptr =  (uint8_t *)sptr.pin;
					}
					break;
				case WRITEOUTPUT_T3000:
					dst_avail = pt_io_avail(OUT,private_header.point_start_instance,private_header.point_end_instance);
					if(dst_avail > 0)
					{
						sptr = put_io_buf(OUT,private_header.point_start_instance);
						ptr =  (uint8_t *)sptr.pout;
					}
					break;
				case WRITEVARIABLE_T3000:        /* write variables  */
					dst_avail = pt_io_avail(VAR,private_header.point_start_instance,private_header.point_end_instance);
					if(dst_avail > 0)
					{
						sptr = put_io_buf(VAR,private_header.point_start_instance);
						ptr =  (uint8_t *)sptr.pvar;
					}
					break;
				case WRITEWEEKLYROUTINE_T3000:
					if(private_header.point_end_instance <= MAX_WR)
					PT_BIND_ELEM(weekly_routines, private_header.point_start_instance);
					break;
				case WRITEANNUALROUTINE_T3000:
					if(private_header.point_end_instance <= MAX_AR)
					PT_BIND_ELEM(annual_routines, private_header.point_start_instance);
					break;
				case WRITEPROGRAM_T3000:
					if(private_header.point_end_instance <= MAX_PRGS)
					PT_BIND_ELEM(programs, private_header.point_start_instance);
					break;
				case WRITEPROGRAMCODE_T3000:
					if(private_header.point_end_instance <= MAX_PRGS && private_header.point_start_instance < MAX_PRGS &&
						(size_t)CODE_ELEMENT * packet_index < sizeof(prg_code[0]))
					{
						ptr = (uint8_t *)(&prg_code[private_header.point_start_instance][CODE_ELEMENT * packet_index]);
						dst_avail = sizeof(prg_code[0]) - (size_t)CODE_ELEMENT * packet_index;
					}
					break;
				case WRITETIMESCHEDULE_T3000:
					if(private_header.point_end_instance <= MAX_WR)
					PT_BIND_ELEM(wr_times, private_header.point_start_instance);
					break;
				case WRITE_SCHEDULE_FLAG:
					if(private_header.point_end_instance <= MAX_WR)
					PT_BIND_ELEM(wr_time_on_off, private_header.point_start_instance);
					break;
				case WRITEANNUALSCHEDULE_T3000:
					if(private_header.point_end_instance <= MAX_AR)
					PT_BIND_ELEM(ar_dates, private_header.point_start_instance);
					break;
				case WRITETIME_COMMAND:
					PT_BIND_WHOLE(Rtc2);
					break;
				case WRITECONTROLLER_T3000:
					if(private_header.point_end_instance <= MAX_CONS)
					PT_BIND_ELEM(controllers, private_header.point_start_instance);
					break;
				case WRITEMONITOR_T3000:
					if(private_header.point_end_instance <= MAX_MONITORS)
					PT_BIND_ELEM(monitors, private_header.point_start_instance);
					break;
				case WRITESCREEN_T3000:
					if(private_header.point_end_instance <= MAX_GRPS)
					PT_BIND_ELEM(control_groups, private_header.point_start_instance);
					break;
				case WRITEGROUPELEMENTS_T3000:
					if(private_header.point_end_instance <= MAX_ELEMENTS)
					PT_BIND_ELEM(group_data_new.old_item, private_header.point_start_instance);
					break;
				case WRITE_JSON_SCREEN:
					if(private_header.point_end_instance <= MAX_GRPS)
					PT_BIND_ELEM(group_data_new.new_item.screen, private_header.point_start_instance);
					break;
				case WRITE_JSON_ITEM:
					if(private_header.point_end_instance <= MAX_ELEMENTS_NEW)
					PT_BIND_ELEM(group_data_new.new_item.item, private_header.point_start_instance);
					break;
				case WRITEREMOTEPOINT:
					if(private_header.point_end_instance <= MAXREMOTEPOINTS)
					PT_BIND_ELEM(remote_points_list, private_header.point_start_instance);
					break;
				case WRITE_SETTING:	
					PT_BIND_WHOLE(Setting_Info);
					break;
				case WRITEALARM_T3000:
					if(private_header.point_end_instance <= MAX_ALARMS)
					PT_BIND_ELEM(alarms, private_header.point_start_instance);
			    	break;
				case WRITEUNIT_T3000:
					if(private_header.point_end_instance <= MAX_DIG_UNIT)
					PT_BIND_ELEM(digi_units, private_header.point_start_instance);
			    	break;
				case WRITETABLE_T3000:
					PT_BIND_ELEM(custom_tab, private_header.point_start_instance);
			    	break;
				case WRITEUSER_T3000:
					if(private_header.point_end_instance <= MAX_PASSW)
					PT_BIND_ELEM(passwords, private_header.point_start_instance);
			    	break;
				case WRITE_MISC:
					PT_BIND_WHOLE(MISC_Info);
					break;
				case WRITE_SPECIAL_COMMAND:
					PT_BIND_WHOLE(Write_Special);
					break;
				case WRITEVARUNIT_T3000:
					PT_BIND_WHOLE(var_unit);
					break;
				case WRITEEXT_IO_T3000:
					PT_BIND_WHOLE(extio_points);
					break;
			
				case CLEAR_MONITOR:
					// check whether clear moniotr
					{
						U8_T i;
						for(i = 0;i < MAX_MONITORS * 2;i++)
						{
							//if(Temp_CS.value[header_len + i] == 1) // clear current monitor
							{ // clear current monitor

								flash_trendlog_seg = 0;
								clear_currnet_page();
								flash_trendlog_num[i] = 0;
								save_flash_trendlog_num();
							}
							
						}
					}
					break;

				case WRITE_MSV_COMMAND:					
					PT_BIND_ELEM(msv_data, private_header.point_start_instance);
					break;	

				case WRITE_EMAIL_ALARM:
					PT_BIND_WHOLE(Email_Setting);
				break;
				case WRITE_PVAR:
					if(private_header.point_end_instance < MAX_TEMCOVARS)
						PT_BIND_ELEM(pvars, private_header.point_start_instance);
				break;
				default:
					break;	
					
			} 

			/* The copy length comes from the request: it must fit both the
			   received octet string and what is left of the destination. */
			if(ptr != NULL &&
				(private_header.total_length < header_len ||
				 private_header.total_length > Temp_CS.length ||
				 (size_t)(private_header.total_length - header_len) > dst_avail))
				ptr = NULL;
				
			// write
			if(ptr != NULL)	
			{	 
				status = true;

#if 1//(ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
				if(command == WRITE_BACNET_TO_MDOBUS)
				{
					memcpy(ptr,&Temp_CS.value[header_len],private_header.total_length - header_len);
					// WRITE_BACNET_TO_MDOBUS
					Get_Pkt_Bac_to_Modbus(&private_header);
				}
				else
#endif
				if(private_header.total_length  == private_header.entitysize * (private_header.point_end_instance - private_header.point_start_instance + 1) + header_len)
				{	// check is length is correct 
					if(command == WRITEUSER_T3000)
					{
						U8_T k;
						Password_point *in = (Password_point *)&Temp_CS.value[header_len];
						if(private_header.entitysize != sizeof(Password_point)
							|| private_header.point_start_instance > private_header.point_end_instance
							|| private_header.point_end_instance >= MAX_PASSW)
							return;
						for(k = 0; k <= private_header.point_end_instance - private_header.point_start_instance; k++)
						{
							if(in[k].password[0] == 0)
								memcpy(in[k].password, passwords[private_header.point_start_instance + k].password, sizeof(in[k].password));
						}
					}
					else if(command == WRITE_EMAIL_ALARM)
					{
						Str_Email_point *in = (Str_Email_point *)&Temp_CS.value[header_len];
						if(private_header.total_length - header_len != sizeof(Str_Email_point))
							return;
						if(in->reg.password[0] == 0)
							memcpy(in->reg.password, Email_Setting.reg.password, sizeof(in->reg.password));
					}
					if(command != WRITEOUTPUT_T3000)
					{
						memcpy(ptr,&Temp_CS.value[header_len],private_header.total_length - header_len);
					}
					if(command == WRITEVARIABLE_T3000)
					{
//						Count_Object_Number(OBJECT_ANALOG_VALUE);
//						Count_Object_Number(OBJECT_BINARY_VALUE);
						Count_VAR_Object_Number(AVS);
					}
					if(command == WRITEWEEKLYROUTINE_T3000)          /* write weekly routines*/	
					{		
						check_weekly_routines();						
					}
#if (ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI )
					if(command == WRITEUSER_T3000)
					{
						flag_send_UserList_Broadcast = 1;
						count_send_UserList_Broadcast = 0;
					}
					if(command == WRITETIMESCHEDULE_T3000) 
					{
						// check whether update Sch_To_T8[].f_schedule_sync
						U8_T k,j;
						for(k = 0;k < 100;k++)
						{
							if(Sch_To_T8[k].schedule_index  == private_header.point_start_instance + 1)
							{
								Sch_To_T8[k].f_schedule_sync = 1;
								Sch_To_T8[k].count_send_schedule = 0;
								break;
							}
						}


//						for(k = private_header.point_start_instance;k <= private_header.point_end_instance;k++)
//						{
//							for(j = 0;j < MAX_SCHEDULES_PER_WEEK;j++)
//							{
//								Check_wr_time_on_off(k,j,0);
//							}
//						}

					}
#endif
					if(command == WRITEANNUALROUTINE_T3000)           /* write annual routines*/					
						check_weekly_routines();
					if(command == WRITEINPUT_T3000)
					{	 
						uint8 i;
						i = private_header.point_start_instance;
						if(private_header.point_start_instance == private_header.point_end_instance)							
						{
							sptr = put_io_buf(IN,i);
							CO2_check_calibration(i);
							push_expansion_in_stack(sptr.pin);							
						}	

						for(i = private_header.point_start_instance;i <= private_header.point_end_instance;i++)
						{		
							sptr = put_io_buf(IN,i);
							if(sptr.pin->auto_manual == 1)  // manual
							{
								clear_pulse_counter(i);

							}							
						}

						Count_IN_Object_Number();
					}
					if(command == WRITEOUTPUT_T3000)
					{	 
						uint8 i = 0;
						Str_points_ptr  sptr;
						// suspend output task			
						// if expasion io
						memcpy(ptr,&Temp_CS.value[header_len],private_header.total_length - header_len);
						for(i = private_header.point_start_instance;i <= private_header.point_end_instance;i++)
						//i = private_header.point_start_instance;
						//if(private_header.point_start_instance == private_header.point_end_instance)
						{
							check_output_priority_array(i,0);
							// if extern io, write extern output
							sptr = put_io_buf(OUT,i);
							if(sptr.pout->sub_product == 44/*PM_T38AI8AO6DO*/ || sptr.pout->sub_product == 43/*PM_T36CTA || ptr.pout->sub_product == PM_T3LC*/ )  // new T3
							{
								push_expansion_out_stack(sptr.pout,i,1);
							}
									
						}							
						// resume output task
						// if local io	

//						Count_Object_Number(OBJECT_ANALOG_OUTPUT);
//						Count_Object_Number(OBJECT_BINARY_OUTPUT);
						Count_OUT_Object_Number();
					}

//					if(command == WRITEEXT_IO_T3000)
//						update_extio_to_database();

					if(command == WRITEPROGRAMCODE_T3000)
					{	
						flag_writing_code = 1;
						count_wring_code = 5;
						programs[private_header.point_start_instance].bytes = (prg_code[private_header.point_start_instance][1] * 256 + 
							prg_code[private_header.point_start_instance][0]);			
						
						if(/*packet_index == 0 && */programs[private_header.point_start_instance].bytes == 0)
						{
							programs[private_header.point_start_instance].real_byte = 0;
						}
						else
						{
							//programs[private_header.point_start_instance].real_byte = (private_header.total_length - header_len + CODE_ELEMENT * packet_index);
							programs[private_header.point_start_instance].real_byte = (((programs[private_header.point_start_instance].bytes) / CODE_ELEMENT + 1) * CODE_ELEMENT);
					
						}												
						if(private_header.total_length - header_len + CODE_ELEMENT * packet_index > CODE_ELEMENT * MAX_CODE)
						{
							programs[private_header.point_start_instance].real_byte = 0;
						}
						
							/* recount code lenght once update program code */ 	
						Code_total_length = 0;
						for(j = 0;j < MAX_PRGS;j++)
						{		
							Code_total_length += (programs[j].real_byte);
							if(Code_total_length >= MAX_CODE_SIZE)
									Code_total_length = MAX_CODE_SIZE;
						}
						
					}				

					else if(command == WRITEMONITOR_T3000)
					{ 
						char i;	
						i = private_header.point_start_instance;
						if(private_header.point_start_instance == private_header.point_end_instance)							
							dealwithMonitor(private_header.point_start_instance);
					}	
					else if(command == WRITETIME_COMMAND)
					{ 
						UN_Time Rtc;
						// update current panel	
						Get_RTC_by_timestamp(Rtc2.NEW.timestamp/*,&t*/,&Rtc,1);
						// time sync with PC 
						Setting_Info.reg.update_time_sync_pc = 0;
						//flag_Updata_Clock = 1;
						Rtc_Set(Rtc.Clk.year,Rtc.Clk.mon,Rtc.Clk.day,Rtc.Clk.hour,Rtc.Clk.min,Rtc.Clk.sec,0);
						// after udpate, need intial monitor again
						monitor_init();
						//Rtc_Set(Rtc.Clk.year,Rtc.Clk.mon,Rtc.Clk.day,Rtc.Clk.hour,Rtc.Clk.min,Rtc.Clk.sec,0);
/*						//RTC_Get();
						// time sync other panel
#if (ASIX_MINI || ASIX_CM5)
						Rtc_Set(Rtc.Clk.year,Rtc.Clk.mon,Rtc.Clk.day,Rtc.Clk.hour,Rtc.Clk.min,Rtc.Clk.sec,0);
						//Updata_Clock(0);
						flag_Updata_Clock = 1;
#endif

#if TIME_SYNC	

#if (ASIX_MINI || ASIX_CM5)
						TimeSync(); 
#endif

#if ARM_MINI 
						Send_Time_Sync_To_Network();
#endif
						
#endif*/

					}
					else if(command == WRITE_SETTING)
					{	
						// deal with writen_setting
							dealwith_write_setting(&Setting_Info);
					}
					/*else if(command == WRITEALARM_T3000)
					{
						U8_T i;
						update_alarm_tbl(&alarms[private_header.point_start_instance], private_header.point_end_instance - private_header.point_start_instance + 1 );
//						for(i = private_header.point_start_instance;i <= private_header.point_end_instance;i++ )
//							AlarmSync(1,i,0,Station_NUM);
					}*/

					else if(command == WRITEGROUPELEMENTS_T3000)
					{
						// check whether exist remote point, if exist, add it to remote point list
						U8_T i/*,j*/;
						Point_Net point; 
						S32_T value;		
						
						for(i = private_header.point_start_instance;i < private_header.point_end_instance;i++)
						{  
							if(i < MAX_ELEMENTS) 
							{
								point.number = group_data_new.old_item[i].reg.nPoint_number;
								point.point_type = group_data_new.old_item[i].reg.nPoint_type;
								point.panel = group_data_new.old_item[i].reg.nMain_Panel;
								point.sub_id = group_data_new.old_item[i].reg.nSub_Panel;
								point.network_number = Setting_Info.reg.network_number;	
								
						//		if(point.panel == 0)
								// add points to network points table
								get_net_point_value(&point,&value,1,1);
							}							
						}

						check_graphic_element();
					}

					else if(command == WRITEREMOTEPOINT)
					{	// write remote point value
					put_net_point_value(&(remote_points_list[private_header.point_start_instance].point), \
						&(remote_points_list[private_header.point_start_instance].point_value) \
						,0,1,1);  // OPERATOR  1
					}


					
					else if(command == WRITE_MISC)
					{
						// store it to flash memory
					}
					else if(command == WRITE_SPECIAL_COMMAND)
					{
						// clear com_TX com_Rx ...

						if(Write_Special.reg.clear_health_rx_tx == 0x11)
						{
							uint8 i;

							for( i = 0; i < 3;i++)
							{
								com_tx[i] = 0;
								com_rx[i] = 0;
								collision[i] = 0;
								packet_error[i] = 0;
								timeout[i] = 0;
							}
						}
					}
					
					else if(command == WRITE_EMAIL_ALARM)
					{
					    Save_Email_Setting(); 	
					}
					else if(command == WRITE_MSV_COMMAND)
					{
						Save_MSV();
					}

				}
			}
		}
	}
	else  // read
	{
		uint8_t *src_base = NULL;
		uint32_t src_size = 0;
		uint32_t src_off = 0;
		bool header_read = false;

#define READ_SOURCE(base, size, off) \
		do { src_base = (uint8_t *)(base); src_size = (uint32_t)(size); src_off = (uint32_t)(off); } while (0)
#define READ_ARRAY(arr, idx) \
		READ_SOURCE((arr), sizeof(arr), (uint32_t)(idx) * sizeof((arr)[0]))

		if( Temp_CS.value[2]  == READMONITORDATA_T3000 || Temp_CS.value[2]  == UPDATEMEMMONITOR_T3000
			|| command == READPIC_T3000)
		{
			temp[2] = Graphi_data->command;
			temp[3] = Graphi_data->index;
			temp[4] = Graphi_data->sample_type;
			memcpy(&temp[5],Graphi_data->comm_arg.string,12);
		}
		else
		{
			int32_t read_len;

			if(private_header.command == READ_BACNET_TO_MDOBUS)
			{
				read_len = (int32_t)private_header.entitysize * 2;
			}
			else
			{
				read_len = (int32_t)private_header.entitysize *
					((int32_t)private_header.point_end_instance - (int32_t)private_header.point_start_instance + 1);
			}

			/* Header plus data must fit in temp[] and in one reply APDU. */
			if((read_len < 0) || (read_len > PRIVATE_READ_MAX_LEN))
				return;
			transfer_len = (uint16_t)read_len;
			header_read = true;
		}
		
		switch(command)
		{
			case READ_BACNET_TO_MDOBUS:
			// get packet (transfer bacnet to modbus )				
				Get_Pkt_Bac_to_Modbus(&private_header);
				READ_ARRAY(bacnet_to_modbus, 0);
				break;
			case READOUTPUT_T3000:				
				sptr = put_io_buf(OUT,private_header.point_start_instance);
				ptr =  (uint8_t *)sptr.pout;
				break;
			case READINPUT_T3000:
				sptr = put_io_buf(IN,private_header.point_start_instance);
				ptr =  (uint8_t *)sptr.pin;
				break;
			case READVARIABLE_T3000:
				sptr = put_io_buf(VAR,private_header.point_start_instance);
				ptr =  (uint8_t *)sptr.pvar;
				break;
			case READWEEKLYROUTINE_T3000:
				if(private_header.point_end_instance <= MAX_WR)
				READ_ARRAY(weekly_routines, private_header.point_start_instance);
				break;
			case READANNUALROUTINE_T3000:
				if(private_header.point_end_instance <= MAX_AR)
				READ_ARRAY(annual_routines, private_header.point_start_instance);
				break;
			case READPROGRAM_T3000:
				if(private_header.point_end_instance <= MAX_PRGS)
				READ_ARRAY(programs, private_header.point_start_instance);
				break;
			case READPROGRAMCODE_T3000:
				if(private_header.point_end_instance <= MAX_PRGS)
				READ_SOURCE(prg_code, sizeof(prg_code),
					(uint32_t)private_header.point_start_instance * sizeof(prg_code[0]) + (uint32_t)CODE_ELEMENT * packet_index);
				break;
			case READTIMESCHEDULE_T3000:   /* read time schedule  */
				if(private_header.point_end_instance <= MAX_WR)
				READ_ARRAY(wr_times, private_header.point_start_instance);
				break;
		 	case READANNUALSCHEDULE_T3000:    /* read annual schedule*/
				if(private_header.point_end_instance <= MAX_AR)
				READ_ARRAY(ar_dates, private_header.point_start_instance);				
				break;
			case READ_SCHEDULE_FLAG:
				if(private_header.point_end_instance <= MAX_WR)
				READ_ARRAY(wr_time_on_off, private_header.point_start_instance);	
				break;
			case READTIME_COMMAND:
				// if daylight_saving_time
				 
//				if(Rtc.Clk.year % 5 == 0)
					Rtc2.NEW.timestamp = get_current_time();// + timezone * 36;
//				else
//					Rtc2.NEW.timestamp = swap_double(get_current_time()) - 86400;
				Rtc2.NEW.time_zone = timezone;
				Rtc2.NEW.daylight_saving_time = Daylight_Saving_Time;
				READ_SOURCE(&Rtc2, sizeof(Rtc2), 0);

				break;			
			case READCONTROLLER_T3000:
				if(private_header.point_end_instance <= MAX_CONS)
				{
					READ_ARRAY(controllers, private_header.point_start_instance);

					for( j=0; j<MAX_CONS; j++ )
					{
						get_point_value( (Point*)&controllers[j].input, &controllers[j].input_value );
						get_point_value( (Point*)&controllers[j].setpoint, &controllers[j].setpoint_value );
					}
				}
				break;
			case READMONITOR_T3000 :
				if(private_header.point_end_instance <= MAX_MONITORS)
				READ_ARRAY(monitors, private_header.point_start_instance);				
				break;
	 		case READSCREEN_T3000 :
				if(private_header.point_end_instance <= MAX_GRPS)
				READ_ARRAY(control_groups, private_header.point_start_instance);
				break;
			case READGROUPELEMENTS_T3000:
				if(private_header.point_end_instance <= MAX_ELEMENTS)
				READ_ARRAY(group_data_new.old_item, private_header.point_start_instance);
				break;
				break;
			case READ_JSON_SCREEN:
				if(private_header.point_end_instance <= MAX_GRPS)				
				READ_ARRAY(group_data_new.new_item.screen, private_header.point_start_instance);
				break;
			case READ_JSON_ITEM:
				if(private_header.point_end_instance <= MAX_ELEMENTS_NEW)				
				READ_ARRAY(group_data_new.new_item.item, private_header.point_start_instance);
				break;
			case READREMOTEPOINT:
				if(private_header.point_end_instance <= MAXREMOTEPOINTS)
				READ_ARRAY(points_header, private_header.point_start_instance);
				break;	 
			case READMONITORDATA_T3000:
			// check whether get correct data, if fail no response
				flag_read_monitor = ReadMonitor(Graphi_data);
				transfer_len = 400;
				temp[22] = (U8_T)(Graphi_data->total_seg);
				temp[23] = (Graphi_data->total_seg >> 8);
				temp[24] = (Graphi_data->total_seg) >> 16;
				temp[25] = (Graphi_data->total_seg) >> 24;
			
				temp[18] = (U8_T)(Graphi_data->seg_index);
				temp[19] = (Graphi_data->seg_index >> 8);
				temp[20] = Graphi_data->seg_index >> 16;
				temp[21] = Graphi_data->seg_index >> 24;
				
				
				temp[17] = Graphi_data->special;
				ptr = (uint8_t *)(Graphi_data->asdu);	
				
				break;

			case GET_PANEL_INFO:   // other commad
				Sync_Panel_Info();	
				Panel_Info.reg.protocal = protocal;
				READ_SOURCE(&Panel_Info, sizeof(Panel_Info), 0);	
				break;

			case READ_SETTING:	
				Sync_Panel_Info();
				READ_SOURCE(&Setting_Info, sizeof(Setting_Info), 0);
				break;
			case READVARUNIT_T3000:
				READ_ARRAY(var_unit, 0);
				break;
			case READEXT_IO_T3000:					
				READ_ARRAY(extio_points, 0);
				break;
			case READALARM_T3000:   // 13
				if(private_header.point_end_instance <= MAX_ALARMS)
				READ_ARRAY(alarms, private_header.point_start_instance);
				break;
			case READUNIT_T3000: // digital customer range
				if(private_header.point_end_instance <= MAX_DIG_UNIT)
				READ_ARRAY(digi_units, private_header.point_start_instance);
				break;
			case READTABLE_T3000: // analog customer range
				READ_ARRAY(custom_tab, private_header.point_start_instance);
				break;
			case READUSER_T3000:
				if(private_header.point_start_instance <= private_header.point_end_instance
					&& private_header.point_end_instance < MAX_PASSW
					&& transfer_len <= (private_header.point_end_instance - private_header.point_start_instance + 1) * sizeof(Password_point))
				READ_ARRAY(passwords, private_header.point_start_instance);
				break;
			
			case READ_MISC:
				{
					uint8 i;
					for( i = 0; i < 24;i++)
					{
						MISC_Info.reg.monitor_block_num[i] = flash_trendlog_num[i];
					}
						
					MISC_Info.reg.flag = (0xff55);
					MISC_Info.reg.flag1 = 0x55;
					for( i = 0; i < 3;i++)
					{
						MISC_Info.reg.com_tx[i] = (com_tx[i]);
						MISC_Info.reg.com_rx[i] = (com_rx[i]);
						MISC_Info.reg.collision[i] = (collision[i]);
						MISC_Info.reg.packet_error[i] = (packet_error[i]);
						MISC_Info.reg.timeout[i] = (timeout[i]);
					}	
				}
				READ_SOURCE(&MISC_Info, sizeof(MISC_Info), 0);
				break;
			case READ_MSV_COMMAND:	
				READ_ARRAY(msv_data, private_header.point_start_instance);	
				break;

			case READ_EMAIL_ALARM:
				if(transfer_len <= sizeof(Email_Setting))
				READ_SOURCE(&Email_Setting, sizeof(Email_Setting), 0);	
				break;
			case READ_PVAR:		
				if(private_header.point_end_instance < MAX_TEMCOVARS)			
					READ_ARRAY(pvars, private_header.point_start_instance);
				break;
			default:
				break;
		}

		if(src_base != NULL)
		{
			if(src_off < src_size)
			{
				ptr = src_base + src_off;
				if(transfer_len > src_size - src_off)
					transfer_len = (uint16_t)(src_size - src_off);
			}
			else
			{
				ptr = NULL;
				transfer_len = 0;
			}
		}
#undef READ_ARRAY
#undef READ_SOURCE

		if(header_read)
		{
			temp[1] = (uint8_t)(transfer_len >> 8);
			temp[0] = (uint8_t)transfer_len;
			temp[2] = private_header.command;
			temp[3] = private_header.point_start_instance;
			temp[4] = private_header.point_end_instance;
			temp[5] = (uint8_t)private_header.entitysize ;
			temp[6] = (uint8_t)(private_header.entitysize >> 8);

			if(private_header.command == READPROGRAMCODE_T3000 || private_header.command == WRITEPROGRAMCODE_T3000)
			{
					temp[6] |= (packet_index << 1);
			}
		}

		if(ptr != NULL)	
		{
			if(protocal < 0xa0)  // mstp or bip
			{
				memcpy(&temp[header_len],ptr,transfer_len);
				pt_mask_secrets(command, private_header.point_start_instance, &temp[header_len], transfer_len);
			}
			else
			{
				memcpy(&temp,&apdu[0],14);
				memcpy(&temp[14],ptr,transfer_len);
				pt_mask_secrets(command, private_header.point_start_instance, &temp[14], transfer_len);
			}

		}
		
		status = bacapp_parse_application_data(BACNET_APPLICATION_TAG_OCTET_STRING,	(char *)temp, &data_value);
	} 
	

#if 0	
	if(command == WRITEPIC_T3000)
	{
		status = flag_write_pic;
	}
#endif	
	if((command == WRITEPRGFLASH_COMMAND) || (command == CLEAR_MONITOR))
	{
		status = true;
	}

	if(protocal < 0xa0)  // mstp or bip
	{
		if(status == true)
		{
			memset(temp,0,MAX_APDU);
			private_data_len =
			bacapp_encode_application_data(&temp[0],&data_value);

			private_data.serviceParameters = &temp[0];
			private_data.serviceParametersLen = private_data_len;

			len = uptransfer_encode_apdu(&apdu[0], &private_data);
#if 0		
			if(command == WRITEPIC_T3000)
			{
				if(flag_write_pic == 1)
					Send_UnconfirmedPrivateTransfer(src,&private_data,protocal);
			}
			else 
#endif
			if(command == WRITEPRGFLASH_COMMAND)
			{
				Send_UnconfirmedPrivateTransfer(src,&private_data,protocal);
			}
			if(command == READMONITORDATA_T3000)
			{
				if(flag_read_monitor == 1)
				{
					Send_UnconfirmedPrivateTransfer(src,&private_data,protocal);
				}
			}
			else
			{
				Send_UnconfirmedPrivateTransfer(src,&private_data,protocal);
			}
		}
	}
	else  // Temco private modbus
	{
		U16_T crc_check;
		// send data via temco private modbus
		//uart_init_send_com(protocal - 0xa0);
		crc_check = crc16(temp, transfer_len + 14);
		temp[transfer_len + 14] = (crc_check >> 8);
		temp[transfer_len + 15] = (U8_T)crc_check;
		uart_send_string(temp,transfer_len + 16,protocal - 0xa0);
		
		// �ظ������޸�
//		if(delay_write_setting == 1)
//			dealwith_write_setting(&Setting_Info);
	}

  return;

}


int ptransfer_decode_apdu(
    uint8_t * apdu,
    unsigned apdu_len,
    uint8_t * invoke_id,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;
    unsigned offset = 0;
    if (!apdu)
        return -1;
    /* optional checking - most likely was already done prior to this call */
    if (apdu[0] != PDU_TYPE_CONFIRMED_SERVICE_REQUEST)
        return -1;
    /*  apdu[1] = encode_max_segs_max_apdu(0, MAX_APDU); */
    /* invoke id - filled in by net layer */
    *invoke_id = apdu[2];
    if (apdu[3] != SERVICE_CONFIRMED_PRIVATE_TRANSFER)
        return -1;
    offset = 4;
    if (apdu_len > offset) {
        len =
            ptransfer_decode_service_request(&apdu[offset], apdu_len - offset,
            private_data);
    }

    return len;
}

int uptransfer_decode_apdu(
    uint8_t * apdu,
    unsigned apdu_len,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;
    unsigned offset = 0;

    if (!apdu) {
        return -1;
    }
    /* optional checking - most likely was already done prior to this call */
    if (apdu[0] != PDU_TYPE_UNCONFIRMED_SERVICE_REQUEST) {
        return -1;
    }
    if (apdu[1] != SERVICE_UNCONFIRMED_PRIVATE_TRANSFER) {
        return -1;
    }
    offset = 2;
    if (apdu_len > offset) {
        len =
		  ptransfer_decode_service_request(&apdu[offset], apdu_len - offset,
            private_data);
    }
    return len;
}





/* encode service */
static int pt_encode_apdu(
    uint8_t * apdu,
    uint16_t max_apdu,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;        /* length of each encoding */
    int apdu_len = 0;   /* total length of the apdu, return value */
/*
        Unconfirmed/ConfirmedPrivateTransfer-Request ::= SEQUENCE {
        vendorID               [0] Unsigned,
        serviceNumber          [1] Unsigned,
        serviceParameters      [2] ABSTRACT-SYNTAX.&Type OPTIONAL
    }
*/
    /* unused parameter */
    max_apdu = max_apdu;
    if (apdu) {
        len =
            encode_context_unsigned(&apdu[apdu_len], 0,
            private_data->vendorID);
        apdu_len += len;
        len =
            encode_context_unsigned(&apdu[apdu_len], 1,
            private_data->serviceNumber);
        apdu_len += len;
        len = encode_opening_tag(&apdu[apdu_len], 2);
        apdu_len += len;
        for (len = 0; len < private_data->serviceParametersLen; len++) {
            apdu[apdu_len] = private_data->serviceParameters[len];
            apdu_len++;
        }
        len = encode_closing_tag(&apdu[apdu_len], 2);
        apdu_len += len;
    }

    return apdu_len;
}

int ptransfer_encode_apdu(
    uint8_t * apdu,
    uint8_t invoke_id,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int apdu_len = 0;   /* total length of the apdu, return value */
    int len = 0;

    if (apdu) {
        apdu[0] = PDU_TYPE_CONFIRMED_SERVICE_REQUEST;
        apdu[1] = encode_max_segs_max_apdu(0, MAX_APDU);
        apdu[2] = invoke_id;
        apdu[3] = SERVICE_CONFIRMED_PRIVATE_TRANSFER;
        apdu_len = 4;
        len =
            pt_encode_apdu(&apdu[apdu_len], (uint16_t) (MAX_APDU - apdu_len),
            private_data);
        apdu_len += len;
    }

    return apdu_len;
}

int uptransfer_encode_apdu(
    uint8_t * apdu,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int apdu_len = 0;   /* total length of the apdu, return value */
    int len = 0;

    if (apdu) {
        apdu[0] = PDU_TYPE_UNCONFIRMED_SERVICE_REQUEST;
        apdu[1] = SERVICE_UNCONFIRMED_PRIVATE_TRANSFER;
        apdu_len = 2;
        len =
            pt_encode_apdu(&apdu[apdu_len], (uint16_t) (MAX_APDU - apdu_len),
            private_data);
        apdu_len += len;
    }

    return apdu_len;
}

/* decode the service request only */
int ptransfer_decode_service_request(
    uint8_t * apdu,
    unsigned apdu_len,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;        /* return value */
    int decode_len = 0; /* return value */
    uint32_t unsigned_value = 0;
    /* check for value pointers */
    if (apdu_len && private_data) {
        /* Tag 0: vendorID */
        decode_len = decode_context_unsigned(&apdu[len], 0, &unsigned_value);
        if (decode_len < 0) {
            return -1;
        }
        len = decode_len;
        private_data->vendorID = (uint16_t) unsigned_value;
        /* Tag 1: serviceNumber */
        decode_len = decode_context_unsigned(&apdu[len], 1, &unsigned_value);
        if (decode_len < 0) {
            return -1;
        }
				

        len += decode_len;
        private_data->serviceNumber = unsigned_value;
        /* Tag 2: serviceParameters */
        if (decode_is_opening_tag_number(&apdu[len], 2)) {
            /* a tag number of 2 is not extended so only one octet */
            len++;
            /* don't decode the serviceParameters here */
						
            private_data->serviceParameters = &apdu[len];
            private_data->serviceParametersLen =
                (int) apdu_len - len - 1 /*closing tag */ ;
            /* len includes the data and the closing tag */
            len = (int) apdu_len;
        } else {
            return -1;
        }
    }

    return len;
}

int ptransfer_error_encode_apdu(
    uint8_t * apdu,
    uint8_t invoke_id,
    BACNET_ERROR_CLASS error_class,
    BACNET_ERROR_CODE error_code,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int apdu_len = 0;   /* total length of the apdu, return value */
    int len = 0;        /* length of the part of the encoding */

    if (apdu) {
        apdu[0] = PDU_TYPE_ERROR;
        apdu[1] = invoke_id;
        apdu[2] = SERVICE_CONFIRMED_PRIVATE_TRANSFER;
        apdu_len = 3;
        /* service parameters */
/*
        ConfirmedPrivateTransfer-Error ::= SEQUENCE {
        errorType       [0] Error,
        vendorID        [1] Unsigned,
        serviceNumber [2] Unsigned,
        errorParameters [3] ABSTRACT-SYNTAX.&Type OPTIONAL
    }
*/
        len = encode_opening_tag(&apdu[apdu_len], 0);
        apdu_len += len;
        len = encode_application_enumerated(&apdu[apdu_len], error_class);
        apdu_len += len;
        len = encode_application_enumerated(&apdu[apdu_len], error_code);
        apdu_len += len;
        len = encode_closing_tag(&apdu[apdu_len], 0);
        apdu_len += len;
        len =
            encode_context_unsigned(&apdu[apdu_len], 1,
            private_data->vendorID);
        apdu_len += len;
        len =
            encode_context_unsigned(&apdu[apdu_len], 2,
            private_data->serviceNumber);
        apdu_len += len;
        len = encode_opening_tag(&apdu[apdu_len], 3);
        apdu_len += len;
        for (len = 0; len < private_data->serviceParametersLen; len++) {
            apdu[apdu_len] = private_data->serviceParameters[len];
            apdu_len++;
        }
        len = encode_closing_tag(&apdu[apdu_len], 3);
        apdu_len += len;
    }

    return apdu_len;
}

/* decode the service request only */
int ptransfer_error_decode_service_request(
    uint8_t * apdu,
    unsigned apdu_len,
    BACNET_ERROR_CLASS * error_class,
    BACNET_ERROR_CODE * error_code,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;        /* return value */
    int decode_len = 0; /* return value */
    uint8_t tag_number = 0;
    uint32_t len_value_type = 0;
    uint32_t unsigned_value = 0;

    /* check for value pointers */
    if (apdu_len && private_data) {
        /* Tag 0: Error */
        if (decode_is_opening_tag_number(&apdu[len], 0)) {
            /* a tag number of 0 is not extended so only one octet */
            len++;
            /* error class */
            decode_len =
                decode_tag_number_and_value(&apdu[len], &tag_number,
                &len_value_type);
            len += decode_len;
            if (tag_number != BACNET_APPLICATION_TAG_ENUMERATED) {
                return 0;
            }
            decode_len =
                decode_enumerated(&apdu[len], len_value_type, &unsigned_value);
            len += decode_len;
            if (error_class) {
                *error_class = (BACNET_ERROR_CLASS) unsigned_value;
            }
            /* error code */
            decode_len =
                decode_tag_number_and_value(&apdu[len], &tag_number,
                &len_value_type);
            len += decode_len;
            if (tag_number != BACNET_APPLICATION_TAG_ENUMERATED) {
                return 0;
            }
            decode_len =
                decode_enumerated(&apdu[len], len_value_type, &unsigned_value);
            len += decode_len;
            if (error_code) {
                *error_code = (BACNET_ERROR_CODE) unsigned_value;
            }
            if (decode_is_closing_tag_number(&apdu[len], 0)) {
                /* a tag number of 0 is not extended so only one octet */
                len++;
            } else {
                return 0;
            }
        }
        /* Tag 1: vendorID */
        decode_len = decode_context_unsigned(&apdu[len], 1, &unsigned_value);
        if (decode_len < 0) {
            return -1;
        }
        len += decode_len;
        private_data->vendorID = (uint16_t) unsigned_value;
        /* Tag 2: serviceNumber */
        decode_len = decode_context_unsigned(&apdu[len], 2, &unsigned_value);
        if (decode_len < 0) {
            return -1;
        }
        len += decode_len;
        private_data->serviceNumber = unsigned_value;
        /* Tag 3: serviceParameters */
        if (decode_is_opening_tag_number(&apdu[len], 3)) {
            /* a tag number of 2 is not extended so only one octet */
            len++;
            /* don't decode the serviceParameters here */
            private_data->serviceParameters = &apdu[len];
            private_data->serviceParametersLen =
                (int) apdu_len - len - 1 /*closing tag */ ;
        } else {
            return -1;
        }
        /* we could check for a closing tag of 3 */
    }

    return len;
}

int ptransfer_ack_encode_apdu(
    uint8_t * apdu,
    uint8_t invoke_id,
    BACNET_PRIVATE_TRANSFER_DATA * private_data)
{
    int len = 0;        /* length of each encoding */
    int apdu_len = 0;   /* total length of the apdu, return value */

    if (apdu) {
        apdu[0] = PDU_TYPE_COMPLEX_ACK; /* complex ACK service */
        apdu[1] = invoke_id;    /* original invoke id from request */
        apdu[2] = SERVICE_CONFIRMED_PRIVATE_TRANSFER;   /* service choice */
        apdu_len = 3;
        /* service ack follows */
/*
        ConfirmedPrivateTransfer-ACK ::= SEQUENCE {
        vendorID               [0] Unsigned,
        serviceNumber          [1] Unsigned,
        resultBlock            [2] ABSTRACT-SYNTAX.&Type OPTIONAL
    }
*/
				
				 len =
            encode_context_unsigned(&apdu[apdu_len], 0,
            private_data->vendorID);
        apdu_len += len;
			
        len =
            encode_context_unsigned(&apdu[apdu_len], 1,
            private_data->serviceNumber);
        apdu_len += len;
				
        len = encode_opening_tag(&apdu[apdu_len], 2);
        apdu_len += len;
        for (len = 0; len < private_data->serviceParametersLen; len++) {
            apdu[apdu_len] = private_data->serviceParameters[len];
            apdu_len++;
        }
				
        len = encode_closing_tag(&apdu[apdu_len], 2);
        apdu_len += len;
				
    }

    return apdu_len;
}

/* ptransfer_ack_decode_service_request() is the same as
       ptransfer_decode_service_request */
#endif

