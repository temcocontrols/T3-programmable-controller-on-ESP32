#include <stdio.h>

#include "fw_rev.h"
#include "define.h"
#include "esp_app_desc.h"

#define FW_REV_TEXT_LEN		16
#define FW_REV_FULL_LEN		64

uint16_t fw_rev_value(void)
{
	return (uint16_t)SOFTREV;
}

const char *fw_rev_text(void)
{
	static char text[FW_REV_TEXT_LEN];

	snprintf(text, sizeof(text), "%u.%02u",
	         (unsigned)(SOFTREV / 100), (unsigned)(SOFTREV % 100));

	return text;
}

const char *fw_rev_full(void)
{
	static char full[FW_REV_FULL_LEN];
	const esp_app_desc_t *desc = esp_app_get_description();
	const char *build = "unknown";

	if (desc != NULL && desc->version[0] != '\0')
	{
		build = desc->version;
	}

	snprintf(full, sizeof(full), "%u.%02u %s",
	         (unsigned)(SOFTREV / 100), (unsigned)(SOFTREV % 100), build);

	return full;
}
