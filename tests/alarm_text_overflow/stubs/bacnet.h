#ifndef BACNET_H
#define BACNET_H
#include "types.h"

typedef union
{
	U8_T all[10];
	struct
	{
		U8_T sec;
		U8_T min;
		U8_T hour;
		U8_T day;
		U8_T week;
		U8_T mon;
		U8_T year;
		U16_T day_of_year;
		S8_T is_dst;
	} Clk;
	struct
	{
		U32_T timestamp;
		S8_T time_zone;
		U8_T daylight_saving_time;
		U8_T reserved[4];
	} NEW;
} UN_Time;

#endif
