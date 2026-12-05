#ifndef	FW_REV_H
#define	FW_REV_H

#include <stdint.h>

/* One place that answers "which firmware is this?".

   The number comes from SOFTREV in define.h. The image header is stamped from
   the same macro in pro_info.c, so the registers, the log and the stamp cannot
   drift apart. The build string comes from the application descriptor that the
   linker writes, so it names the commit the image was built from.

   Each text call returns its own static buffer. Copy the string if you need to
   keep two of them at the same time. */

uint16_t fw_rev_value(void);	/* 6909 */

const char *fw_rev_text(void);	/* "69.09", the form the Modbus registers show */

const char *fw_rev_full(void);	/* "69.09 f0d6578-dirty" */

#endif
