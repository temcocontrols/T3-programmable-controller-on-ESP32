#ifndef USER_DATA_H
#define USER_DATA_H

#include "ud_str.h"
#include "monitor.h"
#include "esp_attr.h"
#include "bacnet.h"

#ifndef NEW_IO
#define NEW_IO  0  // 要同步修改bacnet库里的定义
#endif

Str_points_ptr put_io_buf(Point_type_equate type, uint8 point);

#pragma pack(push, 1)

typedef struct
{
	U8_T buf[600];
	U16_T len;
}STR_SEND_BUF;

typedef struct
{
	uint8 harware_rev;
	uint16 firmware_asix;	// ASIX
	uint8 frimware_pic;    // PIC
	uint8 firmware_rev;	// C8051
	uint8 hardware_rev;	// SM5964
	uint8 bootloader_rev;

	uint8 no_used[10];
}Str_Pro_Info;

#define READ_VARIABLES      3
#define WRITE_VARIABLES     6
#define MULTIPLE_WRITE		16
#define CHECKONLINE				0x19
#define CHECKONLINE_WIHTCOM	 0x18

#define TEMCO_MODBUS 		0xff

#define READ_COIL  			0X01
#define READ_DIS_INPUT 	0X02
#define READ_INPUT      0x04
#define WRITE_COIL 			0X05
#define WRITE_MULTI_COIL 0x0f

#define READ_REMOTE_INPUT		0x09

//#define ID_SIZE 19
//typedef	union
//{
//	uint8 all[ID_SIZE];
//	struct
//	{
//		uint8 id;
//		uint8 on_line; // 0: offline    1: online
//		uint8 schedule;
//		uint8 flag;
//		char name[15];
///*  flag formate:
//  7   6  5  4  3   2   1  0
// a/m  output state1 -  -  -  -  -
// */
//	}Str;
//}UN_ID; /*config roution */


#define STORE_ID_LEN	15
typedef	union
{
 int8_t all[39];
 struct
 {
  uint8 id;
  uint8 schedule;
  uint8 flag;
	uint16_t reserved_reg[6];

  uint8 on_line; // 0: offline    1: online
  char name[15];
  uint16_t daysetpoint;
  uint16_t nightsetpoint;
  uint16_t awaysetpoint;
  uint16_t sleepsetpoint;

  /*  flag formate:
  7   6  5  4  3   2   1  0
  a/m  output state1 -  -  -  -  -
  */
 }Str;
}UN_ID; /*config roution */

#if 0
typedef	union
	{
		U8_T all[10];
		struct
		{
			U8_T sec;				/* 0-59	*/
			U8_T min;    		/* 0-59	*/
			U8_T hour;      		/* 0-23	*/
			U8_T day;       		/* 1-31	*/
			U8_T week;  		/* 0-6, 0=Sunday	*/
			U8_T mon;     		/* 1-12	*/
			U8_T year;      		/* 0-99	*/
			U16_T day_of_year; 	/* 0-365	*/
			S8_T is_dst;        /* daylight saving time on / off */

		}Clk;
		struct
    {
        U32_T timestamp;
        S8_T time_zone;
        U8_T daylight_saving_time;
        U8_T reserved[4];
    }NEW;
	}UN_Time;

#endif

typedef union
{
    uint8_t lcddisplay[7];
    struct
    {
        uint8_t display_type; // 0:?????????    1:modbus ??????????
        Point_Net npoint;     //?????input output var ???
    }lcd_mod_reg;

    struct
    {
        uint8_t display_type; // 0:?????????    2:Bacnet ?????????
        unsigned long obj_instance;
        uint8_t point_type;
        uint8_t point_number;
    }lcd_bac_reg;

}lcdconfig;

typedef	union
{
	uint8_t all[400];
	struct
	{
	 uint8_t ip_addr[4];
	 uint8_t subnet[4];
	 uint8_t getway[4];
	 uint8_t mac_addr[6];

	 uint8_t tcp_type;   /* 1 -- DHCP, 0 -- STATIC */

	 uint8_t mini_type;
	 uint8_t debug;

	 Str_Pro_Info pro_info;
	 uint8_t com_config[3];
	 uint8_t refresh_flash_timer;
	 uint8_t en_plug_n_play;

	 uint8_t reset_default;	  // write 88
	 uint8_t com_baudrate[3];

	 uint8_t  en_username;  // 2-enalbe  1 - disable 0: unused
	 uint8_t  cus_unit;

	 uint8_t usb_mode;
	 uint8_t network_number;
	 uint8_t panel_type;

	 S8_T panel_name[20];
	 uint8_t en_panel_name;
	 uint8_t panel_number;

	uint8_t dyndns_user[32]; // no used
	uint8_t dyndns_pass[32]; // no used
	uint8_t dyndns_domain[32]; // no used
	uint8_t en_dyndns;  			// 0 - no  1 - disable 2 - enable
	uint8_t dyndns_provider;  // 0- www.3322.org 1-www.dyndns.com  2 - www.no-ip.com 3 - temco server
	uint16_t dyndns_update_time;  // xx min
	uint8_t en_sntp;		// 0 - no  1 - disable 2 - timeserver1, 3 - timeserver2 , 4 - timeserver3 5 - customer timersverver  - 200 local PC
	S16_T time_zone;
	uint32_t sn;

	UN_Time update_dyndns;
	uint16_t mstp_network_number;
	uint8_t BBMD_EN;
	uint8_t sd_exist;

	uint16_t tcp_port;
	uint8_t modbus_id;
	uint32_t instance;

	uint32_t update_sntp_last_time;
	uint8_t Daylight_Saving_Time;

	S8_T sntp_server[30];
	U8_T zigbee_exist;  // 0x74 - exist

	U8_T LCD_time_off_delay;//U8_T backlight;
	U8_T update_time_sync_pc;   //  0 - finished  1 - ask updating
	U8_T en_time_sync_with_pc;  // 0 - time server 1 - pc
	U8_T sync_with_ntp_result; // 0 - fail , 1 - ok

//	U8_T network_ID[3];
	U8_T MSTP_ID;
	U16_T zigbee_module_id;
	U8_T MAX_MASTER;
	U8_T specila_flag;
	// bit0 -> support PT1K, 0 - NO PT1K , 1- PT1K
	// bit1 -> support PT100, 0 - NO PT100 , 1- PT100

	U8_T uart_parity[3];  // 2- Even  1 - Odd  0 - none
	U8_T uart_stopbit[3];
//	USART_StopBits_1        0
// 	USART_StopBits_0_5      1
// 	USART_StopBits_2        2
// 	USART_StopBits_1_5  		3

	lcdconfig display_lcd;
	U8_T start_month;
	U8_T start_day;
	U8_T end_month;
	U8_T end_day;

	U8_T network_number_hi;
	U8_T webview_json_flash; //value 1 old way     value 2  new way for jsaon

	U8_T max_var;
	U8_T max_in;
	U8_T max_out;

	U8_T fix_com_config; // 0
	U8_T write_flash;
	}reg;
}Str_Setting_Info;

typedef union
{
    uint8_t all[400];
    struct
    {
        unsigned char smtp_type;  //  0   ipaddress   // 1   domain
        unsigned char smtp_ip[4];
        char smtp_domain[40];
        unsigned short smtp_port;
        char email_address[60];
        char user_name[60];
        char password[20];
        char secure_connection_type;  //0 -NULL   1-SSL   2-TLS
		char To1Addr[60];
		char To2Addr[60];
		uint8_t error_code;
    }reg;
}Str_Email_point;

typedef union
{
    uint8_t all[400];
    struct
    {
		/* WireGuard configuration */
		U8_T wireguard_enable;
		/* 66 bytes = 33 Modbus regs x 2 chars; matches T3000 Str_Wireguard_point */
		U8_T wireguard_private_key[66];
		U8_T wireguard_peer_public_key[66];
		U8_T wireguard_preshared_key[66];
		U8_T wireguard_local_ip[4];
		/* Netmask is fixed to 255.255.255.0 */
		U16_T wireguard_port;  /* Both local and peer use same port */
		U8_T wireguard_peer_ip[4];
		/* Keepalive is fixed to 25 seconds */
		/* Ping address is fixed to 10.0.0.1 */
		U8_T reserved[191];
    }reg;
}Str_Wireguard_point;

/* Hub GSM/LTE live status — packed; aligned with Modbus 2251-2300 (modbus.h MODBUS_GSM_*). */
typedef union
{
	uint8_t all[400];
	struct
	{
		U8_T modem_state;       /* 2251 a7608_state_t */
		U8_T ppp_state;         /* 2252 hub_ppp_state_t */
		U8_T flags;             /* 2253 GSM_FLAG_* */
		U8_T active_sim;        /* 2254 0=none, 1=SIM1, 2=SIM2 */
		U8_T csq;               /* 2255 0-31, 99=unknown */
		S8_T rssi_dbm;          /* 2256 signed dBm; 0 if invalid */
		U8_T creg_stat;         /* 2257 */
		U8_T cereg_stat;        /* 2258 */
		U8_T ip[4];             /* 2259-2262 PPP/cellular IPv4 */
		U16_T status_age_s;     /* 2263 seconds since last refresh */
		U16_T last_error;       /* 2264 low 16 bits of esp_err_t */
		U8_T operator_name[32]; /* 2265-2280, 2 chars per register */
		U8_T apn[32];           /* 2281-2296, 2 chars per register */
		U8_T reserved[320];     /* 2297-2300 + pad to 400 bytes */
	} reg;
} Str_Gsm_status_point;

/* Hub MQTT client config — Modbus 2301-2450; BACnet READ/WRITE_MQTT_CFG 46/146. */
typedef union
{
	uint8_t all[400];
	struct
	{
		U8_T enable;            /* 2301 */
		U8_T connected;         /* 2302 RO */
		U16_T port;             /* 2303 default 1883 */
		char broker[64];        /* 2304-2335 */
		char username[32];      /* 2336-2351 */
		char password[32];      /* 2352-2367 */
		char client_id[32];     /* 2368-2383 */
		char pub_topic[64];     /* 2384-2415 */
		char sub_topic[64];     /* 2416-2447 */
		U8_T reserved[108];
	} reg;
} Str_Mqtt_point;

/* Hub SNMP agent config — Modbus 2451-2550; BACnet READ/WRITE_SNMP_CFG 47/147. */
typedef union
{
	uint8_t all[400];
	struct
	{
		U8_T enable;            /* 2451 */
		U8_T running;           /* 2452 RO */
		U16_T port;             /* 2453 default 161 */
		char ro_community[32];  /* 2454-2469 */
		char rw_community[32];  /* 2470-2485 */
		U8_T trap_dest_ip[4];   /* 2486-2489 */
		U16_T trap_dest_port;   /* 2490 default 162 */
		char sys_name[32];      /* 2491-2506 */
		char sys_location[32];  /* 2507-2522 */
		char sys_contact[32];   /* 2523-2538 */
		U8_T reserved[230];
	} reg;
} Str_Snmp_point;

typedef	union
{
	uint8_t all[400];
	struct
	{
	 uint16_t flag; // 0x55ff
	 uint32_t monitor_block_num[24];
	 uint8_t operate_time[12][4];

	 uint8_t flag1; // network health  0x55
	 uint32_t com_rx[3];
	 uint32_t com_tx[3];
	 uint16_t collision[3];  // id collision
	 uint16_t packet_error[3];  // bautrate not match
	 uint16_t timeout[3];
	}reg;
}Str_MISC;

typedef union
{
		uint8_t all[30];
		struct
		{
			uint8_t product_id;
			uint8_t port;
			uint8_t modbus_id;
			uint32_t last_contact_time;
			uint8_t input_start;
			uint8_t input_end;
			uint8_t output_start;
			uint8_t output_end;
			uint32_t sn;
			S8_T reserved_reg[15];
		}reg;
}Str_Extio_point;



#define PIC_PACKET_STACK 50
#define PIC_PACKET_LEN  400
typedef struct
{
	U8_T flag;
	U8_T buf[PIC_PACKET_LEN];
	U8_T retry;
	U16_T index;
	U8_T file; // which picture
}STR_STORE_PIC;


typedef enum { WRITE_SD_OK = 0,WAIT_FOR_SD} E_OPERATE_SD;



#define USER_DATA_HEADER_LEN 7

#define MAX_RETRY_SEND_BIP 5

extern U32_T	timeCount1,timeCount2;
//extern uint8_t invokeid_bip;
extern uint8_t  invokeid_mstp;
extern uint8_t  flag_receive_netp;	// network points
extern uint8_t  flag_receive_netp_temcovar;
//extern uint8_t  flag_receive_netp_temcoreg;
extern uint8_t  temcovar_panel;
//extern uint8_t  temcoreg[20];
extern uint8_t  temcovar_panel_invoke;
//extern uint8_t  temcoreg_panel_invoke;
extern uint8_t  flag_receive_netp_modbus;	// network points
extern uint8_t  flag_receive_rmbp;  // remote bacnet points
extern U8_T Send_Whois_Flag;
extern U8_T Send_Time_Sync;
extern U8_T  count_send_bip;
//extern U8_T count_bip_connect;
//extern U8_T Send_bip_Flag;
//extern U8_T  Send_bip_address[6];
//extern U8_T  Send_bip_count;
//extern U8_T Send_bip_Flag2;
//extern U8_T  Send_bip_address2[6];
//extern U8_T  Send_bip_count2;
//extern U8_T flag_get_network_point;
extern U8_T remote_modbus_index;
extern U8_T remote_bacnet_index;
extern U8_T  network_point_index;
extern U8_T remote_mstp_panel_index;

extern uint8_t Send_Private_Flag;
extern uint16_t count_Private;
extern U8_T Send_I_Am_Flag;
extern U8_T Send_Read_Property;
extern U8_T  MSTP_Send_buffer[600];
extern U16_T MSTP_buffer_len;
extern STR_MSTP_REV_HEADER  MSTP_Rec_Header;
extern U8_T  MSTP_Rec_buffer[600];
extern S8_T   just_load;

extern const uint8_t mon_table[12];
extern uint16_t 	start_day;
extern uint16_t		end_day;
void Calculate_DSL_Time(void);


extern FRAME_ENTRY 								 SendFrame[MAX_SEND_FRAMES];
//extern STR_PTP  Ptp_para;
//extern UNITDATA_PARAMETERS  		NL_PARAMETERS;
//extern Routing_Table                Routing_table[MAX_Routing_table];

extern U8_T flag_Updata_Clock;
extern U32_T  update_sntp_last_time;
extern uint8_t  BACnet_Port;
extern uint32_t   Instance;
extern U8_T  boot;
//extern U8_T  flag_E2_changed;
//extern U32_T  changed_index;
//extern U32_T  changed_index2;

extern EXT_RAM_BSS_ATTR Str_Remote_TstDB        Remote_tst_db;
extern EXT_RAM_BSS_ATTR Str_Panel_Info 	    		Panel_Info;
extern EXT_RAM_BSS_ATTR Str_Setting_Info     		Setting_Info;
extern EXT_RAM_BSS_ATTR Str_MISC  						 	MISC_Info;
extern EXT_RAM_BSS_ATTR Str_Special  Write_Special;


extern Str_in_point 		*new_inputs;
extern Str_out_point 		*new_outputs;
extern Str_variable_point 	*new_vars;
void bacnet_io_buffers_bind(void);
void init_bound_io_defaults(void);
extern EXT_RAM_BSS_ATTR Str_in_point  inputs[MAX_INS];
extern EXT_RAM_BSS_ATTR Str_out_point  	outputs[MAX_OUTS];
//extern Str_out_point   	*outputs;
extern uint8_t				 				 no_outs;
//extern Str_in_point    	*inputs;
extern uint8_t				 				 no_ins;

extern Info_Table			 						 info[18];

extern U8_T  month_length[12];
extern U32_T 				timestart;	   /* seconds since the beginning of the year */
extern U32_T 				time_since_1970;   /* seconds since the beginning of 2010 */
extern In_aux					 						 in_aux[MAX_IO_POINTS];
extern Con_aux				 							 con_aux[MAX_CONS];
//extern Mon_aux                      mon_aux[MAX_MONITORS];
extern Monitor_Block		 			mon_block[2 * MAX_MONITORS];
//extern S8_T 				         mon_data_buf[sizeof(Monitor_Block) * 2 * MAX_MONITORS];
extern Mon_Data 			 		*Graphi_data;
extern S8_T 				 			Garphi_data_buf[sizeof(Mon_Data)];

extern EXT_RAM_BSS_ATTR S8_T   var_unit[MAX_VAR_UNIT][VAR_UNIT_SIZE];
extern EXT_RAM_BSS_ATTR Str_Extio_point  extio_points[MAX_EXTIO];

//extern S16_T                          MAX_MONITOR_BLOCKS;
//extern U8_T                         free_mon_blocks;


extern char  panelname[20];
//extern U8_T 	client_ip[4];
//extern U8_T newsocket;

extern Alarm_point 		     				 alarms[MAX_ALARMS];
extern U8_T 			     							 ind_alarms;
extern Alarm_set_point 		    			 alarms_set[MAX_ALARMS_SET];
extern U8_T 			     							 ind_alarms_set;
extern U16_T                 alarm_id;
extern S8_T                         new_alarm_flag;

extern EXT_RAM_BSS_ATTR Units_element		     				 digi_units[MAX_DIG_UNIT];
extern U8_T 					 		ind_passwords;
extern EXT_RAM_BSS_ATTR Password_point			 			passwords[ MAX_PASSW ];

extern Str_Email_point Email_Setting;

extern EXT_RAM_BSS_ATTR Str_Wireguard_point wireguard_point;
extern EXT_RAM_BSS_ATTR Str_Gsm_status_point gsm_status_point;
extern EXT_RAM_BSS_ATTR Str_Mqtt_point mqtt_point;
extern EXT_RAM_BSS_ATTR Str_Snmp_point snmp_point;
void get_advertised_ip_bytes(uint8_t ip[4]);

extern EXT_RAM_BSS_ATTR Str_variable_point		 		 vars[MAX_VARS + 12];
extern EXT_RAM_BSS_ATTR Str_controller_point 	 			 controllers[MAX_CONS];
extern EXT_RAM_BSS_ATTR Str_totalizer_point           totalizers[MAX_TOTALIZERS];
extern EXT_RAM_BSS_ATTR Str_monitor_point		 				 monitors[MAX_MONITORS];
extern EXT_RAM_BSS_ATTR Str_monitor_point		 			backup_monitors[MAX_MONITORS]/* _at_ 0x12800*/;
//extern Aux_group_point        	 		 aux_groups[MAX_GRPS];
//extern S8_T                     		 Icon_names[MAX_ICONS][14];
extern EXT_RAM_BSS_ATTR Control_group_point  	 		 control_groups[MAX_GRPS];
//extern Str_grp_element			 	    		 group_data[MAX_ELEMENTS];
extern EXT_RAM_BSS_ATTR 	Str_grp_element_new   		group_data_new;
extern S16_T 					 							 total_elements;
extern S16_T 					 							 group_data_length;

//extern U32_T 				 		SD_lenght[MAX_MONITORS * 2];
extern U32_T 				 		SD_block_num[MAX_MONITORS * 2];

//extern Str_mon_element          read_mon_point_buf[MAX_MON_POINT];
//extern Str_mon_element          write_mon_point_buf[MAX_MONITORS * 2][MAX_MON_POINT];
extern Str_mon_element 		write_mon_point_buf_to_flash[MAX_MON_POINT_FLASH];
extern Str_mon_element      read_mon_point_buf_from_flash[MAX_MON_POINT_READ];

extern EXT_RAM_BSS_ATTR Str_weekly_routine_point  		 weekly_routines[MAX_WR] ;
extern EXT_RAM_BSS_ATTR Wr_one_day				 		wr_times[MAX_WR][MAX_SCHEDULES_PER_WEEK];
extern EXT_RAM_BSS_ATTR Str_annual_routine_point	 	 annual_routines[MAX_AR];
extern EXT_RAM_BSS_ATTR U8_T                         ar_dates[MAX_AR][AR_DATES_SIZE];
extern EXT_RAM_BSS_ATTR U8_T	  wr_time_on_off[MAX_WR][MAX_SCHEDULES_PER_WEEK][8];
 /* Assume bit0 from octet0 = Jan 1st */
extern EXT_RAM_BSS_ATTR Str_program_point	     			 programs[MAX_PRGS];
extern S8_T 			    	 			*program_address[MAX_PRGS]; /*pointer to code*/
extern EXT_RAM_BSS_ATTR U8_T    	    	 	 prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
extern U16_T			 	 			Code_len[MAX_PRGS];
extern U16_T 			 				Code_total_length;
extern Str_array_point 	     			 arrays[MAX_ARRAYS];
extern S32_T  			    				*arrays_address[MAX_ARRAYS];
extern long			    					arrays_data[MAX_ARRAYS_DATA];
extern Str_table_point			 				 custom_tab[MAX_TBLS];
extern U16_T                         PRG_crc;
extern U8_T  *prog;
extern S32_T  stack[20];
extern S32_T  *index_stack;
extern U8_T  *time_buf;
extern U32_T  cond;
extern S32_T  v, value;
extern S32_T  op1,op2;
extern S32_T  n,*pn;

extern S8_T  message[ALARM_MESSAGE_SIZE+26+10];
extern U8_T alarm_flag;
extern S8_T alarm_at_all;
extern S8_T ind_alarm_panel;
extern S8_T alarm_panel[5];
extern U16_T alarm_index;
extern U32_T                       miliseclast_cur;
extern U32_T                       miliseclast;


extern POINTS_HEADER			      points_header[MAXREMOTEPOINTS];


extern EXT_RAM_BSS_ATTR NETWORK_POINTS      		 network_points_list[MAXNETWORKPOINTS];	 /* points wanted by others */
extern Byte              			  number_of_network_points_bacnet;
extern Byte              			  number_of_network_points_modbus;

extern EXT_RAM_BSS_ATTR REMOTE_POINTS		   		  remote_points_list[MAXREMOTEPOINTS];
extern Byte              			  number_of_remote_points_bacnet;
extern Byte              			  number_of_remote_points_modbus;


extern U16_T Last_Contact_Network_points[MAXNETWORKPOINTS];
extern U16_T Last_Contact_Remote_points[MAXREMOTEPOINTS];


extern U8_T remote_panel_num;

#define MAX_REMOTE_PANEL_NUMBER 30
extern STR_REMOTE_PANEL_DB  remote_panel_db[MAX_REMOTE_PANEL_NUMBER];

//extern BACNET_DATE Local_Date;
//extern BACNET_TIME Local_Time;

extern Byte	 Station_NUM;
extern Byte  MAX_MASTER;
extern 	U8_T panel_number;
extern U16_T SW_REV;
extern U8_T webview_json_flash;


extern uint8 max_inputs;
extern uint8 max_outputs;
extern uint8 max_vars;

extern S16_T timezone;
extern U8_T Daylight_Saving_Time;

//extern U8_T  flag_Moniter_changed;
//extern U8_T count_monitor_changed;
//extern U8_T  table_bank[TABLE_BANK_LENGTH];
extern U8_T const table_bank[TABLE_BANK_LENGTH];

extern STR_STORE_PIC store_pic[PIC_PACKET_STACK];

void init_panel(void);



void update_timers( void );



#define DEFUATL_REMOTE_NETWORK_VALUE 0x55555555

#if (ARM_MINI || ARM_CM5 || ARM_TSTAT_WIFI)
extern UN_ID  ID_Config[254];
extern U8_T  ID_Config_Sche[254];
#endif

extern U8_T  output_pri_live[MAX_OUTS];
extern float  output_priority[MAX_OUTS][16];
extern float  output_relinquish[MAX_OUTS];


U16_T convert_pointer_to_word( U8_T *iAddr );  //	 mGetPointWord
U32_T convert_pointer_to_double( U8_T *iAddr ) ;  // DoulbemGetPointWord

void Initial_Panel_Info(void);
void Sync_Panel_Info(void);

typedef union
{
    unsigned long ldata;
    float  fdata;
}FloatLongType;

#define FLOAT_TYPE_ABCD  1
#define FLOAT_TYPE_CDAB  2
#define FLOAT_TYPE_BADC  3
#define FLOAT_TYPE_DCBA  4


void Float_to_Byte(float f, unsigned char mybyte[],  unsigned char ntype);
//void Byte_to_Float(float *f, unsigned char mybyte[],unsigned char ntype);
void Byte_to_Float(float *f, S32_T val_ptr,unsigned char ntype);


U8_T check_remote_point_list(Point_Net *point,U8_T *index, U8_T protocal);

void put_remote_point_value( S16_T index, S32_T *val_ptr, S16_T prog_op , uint8_t protocal);
void add_remote_point(U8_T id,U8_T point_type,U8_T high_5bit,U8_T number,S32_T val_ptr,U8_T specail,U8_T float_type);
void put_network_point_value( S16_T index, S32_T *val_ptr, S16_T prog_op );
void add_network_point(U8_T panel,U8_T id,U8_T point_type,U8_T number,S32_T val_ptr,U8_T specail,U8_T float_type);

void change_panel_number_in_code(U8_T old, U8_T new_panel);

void check_graphic_element(void);
void check_weekly_routines(void);
void check_annual_routines(void);
void check_output_priority_array(U8_T i,U8_T HOA);
void check_output_priority_HOA(U8_T i);
void check_output_priority_array_without_AM(U8_T i);
void output_dead_master(void);
void clear_dead_master(void);


void push_expansion_out_stack(Str_out_point* ptr,uint8 point,uint8_t type);
void push_expansion_in_stack(Str_in_point* ptr);

U32_T get_current_time(void);

int GetRemotePoint(uint8_t object_type,uint32_t object_instance,uint8_t panel,uint8_t sub_id,uint8_t protocal);
int GetPrivateBacnetToModbusData(uint32_t deviceid, uint16_t start_reg, int16_t readlength, uint16_t *data_out,uint8_t protocal);
int WritePrivateBacnetToModbusData(uint32_t deviceid, int16_t start_reg, uint16_t writelength, uint32_t data_in);
void clear_dead_master(void);


extern u8 rec_mstp_index;  // for i-am
extern u8 send_mstp_index;
extern EXT_RAM_BSS_ATTR STR_SEND_BUF mstp_bac_buf[10];

extern u8 rec_mstp_index1; // response packets form
extern u8 send_mstp_index1;
extern EXT_RAM_BSS_ATTR STR_SEND_BUF mstp_bac_buf1[10];

uint8_t Get_panel_by_deviceid(uint16_t deviceid);
U32_T Get_device_id_by_panel(uint8 panel,uint8 sub,uint8 protocal);
U8_T Get_address_by_panel(uint8 panel,U8_T *addr);
U8_T Get_address_by_instacne(uint32_t instnace,U8_T *addr);

#endif


#pragma pack(pop)
