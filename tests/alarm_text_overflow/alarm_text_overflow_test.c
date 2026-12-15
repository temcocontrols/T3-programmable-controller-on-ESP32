#include "user_data.h"
#include "alarm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * Security properties for the control-program alarm opcodes:
 *
 * - Alarm text supplied in a program image must not be written past the
 *   interpreter message buffer, and the terminating zero must land inside
 *   that buffer.
 * - The same text must not be written or read outside the alarm record's
 *   message field when an alarm is stored.
 * - An alarm opcode with no comparison marker must not crash the scan.
 * - The delayed-alarm opcode has the same unchecked length and is covered
 *   for both the true and false condition arms.
 *
 * The cases call exec_program() in temco_bacnet/private/decode.c, which is
 * the scan the control task runs, and generatealarm() in alarm.c. They fail
 * while those copies use the raw program length.
 */

extern S16_T exec_program(S16_T current_prg, U8_T *prog_code);

U8_T *prog;
S32_T stack[20];
S32_T *index_stack;
U8_T *time_buf;
U32_T cond;
S32_T v, value;
S32_T op1, op2;
S32_T n, *pn;
S8_T message[ALARM_MESSAGE_SIZE + 26 + 10];
U8_T alarm_flag;
S8_T alarm_at_all;
S8_T ind_alarm_panel;
S8_T alarm_panel[5];
U16_T alarm_index;
uint32_t system_timer;
Byte Station_NUM;
U8_T panel_number;
Alarm_point alarms[MAX_ALARMS];
U8_T ind_alarms;
U16_T alarm_id;
S8_T new_alarm_flag;
U8_T flag_sendemail;
char send_message[200];
UN_Time Rtc;
U16_T Test[50];
U8_T current_online[32];
Str_controller_point controllers[MAX_CONS];
Wr_one_day wr_times[MAX_WR][MAX_SCHEDULES_PER_WEEK];
Str_array_point arrays[MAX_ARRAYS];
S32_T *arrays_address[MAX_ARRAYS];
U8_T remote_panel_num;
STR_REMOTE_PANEL_DB remote_panel_db[MAX_REMOTE_PANEL_NUMBER];

uint32 get_current_time(void)
{
	return 0;
}

U8_T Get_Mini_Type(void)
{
	return 0;
}

void Set_icon_config(U8_T icon_config)
{
	(void)icon_config;
}

S16_T get_point_value(Point *point, S32_T *val_ptr)
{
	(void)point;
	if (val_ptr)
		*val_ptr = 0;
	return 0;
}

S16_T get_net_point_value(Point_Net *p, S32_T *val_ptr, U8_T mode, U8_T flag)
{
	(void)p;
	(void)mode;
	(void)flag;
	if (val_ptr)
		*val_ptr = 0;
	return 0;
}

S16_T put_point_value(Point *point, S32_T *val_ptr, S16_T aux, S16_T prog_op)
{
	(void)point;
	(void)val_ptr;
	(void)aux;
	(void)prog_op;
	return 0;
}

S16_T put_net_point_value(Point_Net *point, S32_T *val_ptr, S16_T aux, S16_T prog_op, U8_T mode)
{
	(void)point;
	(void)val_ptr;
	(void)aux;
	(void)prog_op;
	(void)mode;
	return 0;
}

Str_points_ptr put_io_buf(Point_type_equate type, uint8 point)
{
	Str_points_ptr ptr;
	(void)type;
	(void)point;
	memset(&ptr, 0, sizeof(ptr));
	return ptr;
}

enum {
	PRG_INDEX = 2,
	PANEL = 4,
	LINE_MARK = 0x01,
	END_MARK = 0xFE,
	EXPR_END = 0xFF,
	CONST_OP = 0x9D,
	ALARM_OP = 0x41,
	DALARM_OP = 0x43,
	TOK_LT = 0x6D,
	TOK_GT = 0x6E
};

_Static_assert(sizeof(message) == ALARM_MESSAGE_SIZE + 26 + 10, "message buffer");
_Static_assert(sizeof(((Alarm_point *)0)->alarm_message) == ALARM_MESSAGE_SIZE + 1,
	"alarm message field");

static void die(const char *why)
{
	fprintf(stderr, "%s\n", why);
	_exit(1);
}

static void put_const(U8_T **cursor, S32_T number)
{
	U8_T *p = *cursor;
	p[0] = CONST_OP;
	memcpy(p + 1, &number, sizeof(number));
	*cursor = p + 5;
}

/* Layout consumed by exec_program(): a non-zero first length, an empty
 * local section, an empty timer section, and the code offset. */
static U8_T *program_code(U8_T *image)
{
	memset(image, 0, 512);
	image[0] = 1;
	image[4] = 8;
	return image + 10;
}

static void finish(U8_T *p)
{
	*p = END_MARK;
}

static void alarm_statement(U8_T *at, int marker, unsigned text_len, int flag)
{
	U8_T *p = at;
	unsigned i;

	*p++ = LINE_MARK;
	*p++ = 1;
	*p++ = 0;
	*p++ = ALARM_OP;
	put_const(&p, 0);
	*p++ = (U8_T)marker;
	put_const(&p, 0);
	*p++ = EXPR_END;
	put_const(&p, 0);
	*p++ = EXPR_END;
	*p++ = (U8_T)text_len;
	for (i = 0; i < text_len; i++)
		p[i] = (U8_T)('A' + (i % 26));
	p += text_len;
	*p++ = (U8_T)flag;
	finish(p);
}

static void dalarm_statement(U8_T *at, int condition, unsigned text_len)
{
	U8_T *p = at;
	unsigned i;

	*p++ = LINE_MARK;
	*p++ = 1;
	*p++ = 0;
	*p++ = DALARM_OP;
	put_const(&p, condition);
	*p++ = EXPR_END;
	memset(p, 0, 4);
	p += 4;
	*p++ = (U8_T)text_len;
	for (i = 0; i < text_len; i++)
		p[i] = (U8_T)('A' + (i % 26));
	p += text_len;
	memset(p, 0, 4);
	p += 4;
	finish(p);
}

static void alarms_stay_inside_records(void)
{
	int j;

	for (j = 0; j < MAX_ALARMS; j++) {
		Alarm_point *slot = &alarms[j];
		size_t nmsg;

		if (slot->alarm == 0)
			continue;
		nmsg = 0;
		while (nmsg < sizeof(slot->alarm_message) && slot->alarm_message[nmsg] != 0)
			nmsg++;
		if (nmsg == sizeof(slot->alarm_message))
			die("alarm message is not terminated inside the record");
		if (slot->none[0] != 0 || slot->none[1] != 0 || slot->none[2] != 0 ||
			slot->none[3] != 0 || slot->none[4] != 0)
			die("alarm text overwrote the record past the message field");
		if (slot->prg != (U8_T)(PRG_INDEX + 1) || slot->alarm_panel != PANEL)
			die("alarm text overwrote the program or panel stored with the record");
	}
}

static void run_image(U8_T *image)
{
	memset(alarms, 0, sizeof(alarms));
	memset(message, 0, sizeof(message));
	memset(send_message, 0, sizeof(send_message));
	alarm_id = 0;
	ind_alarms = 0;
	new_alarm_flag = 0;
	flag_sendemail = 0;
	Station_NUM = PANEL;
	system_timer = 0;
	exec_program(PRG_INDEX, image);
	alarms_stay_inside_records();
}

static void alarm_lt_length_255(void)
{
	U8_T image[512];
	alarm_statement(program_code(image), TOK_LT, 255, 1);
	run_image(image);
}

static void alarm_gt_length_255(void)
{
	U8_T image[512];
	alarm_statement(program_code(image), TOK_GT, 255, 1);
	run_image(image);
}

static void alarm_text_longer_than_record(void)
{
	U8_T image[512];
	/* Fits in the 94-byte interpreter buffer, not in the alarm record. */
	alarm_statement(program_code(image), TOK_LT, 70, 1);
	run_image(image);
}

static void dalarm_true_length_255(void)
{
	U8_T image[512];
	dalarm_statement(program_code(image), 1, 255);
	run_image(image);
}

static void dalarm_false_length_255(void)
{
	U8_T image[512];
	dalarm_statement(program_code(image), 0, 255);
	run_image(image);
}

static void alarm_without_comparison_marker(void)
{
	U8_T image[512];
	/* 0x11 is neither comparison marker. Length is still unchecked. */
	alarm_statement(program_code(image), 0x11, 255, 1);
	run_image(image);
}

struct case_entry {
	const char *name;
	void (*fn)(void);
};

static int run_case(const struct case_entry *entry)
{
	pid_t pid = fork();
	int status = 0;

	if (pid < 0)
		return 1;
	if (pid == 0) {
		entry->fn();
		_exit(0);
	}
	if (waitpid(pid, &status, 0) < 0)
		return 1;
	if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
		printf("PASS %s\n", entry->name);
		return 0;
	}
	if (WIFSIGNALED(status))
		fprintf(stderr, "FAIL %s (signal %d)\n", entry->name, WTERMSIG(status));
	else
		fprintf(stderr, "FAIL %s (exit %d)\n", entry->name,
			WIFEXITED(status) ? WEXITSTATUS(status) : -1);
	return 1;
}

int main(void)
{
	static const struct case_entry cases[] = {
		{"alarm_lt_length_255_does_not_overflow", alarm_lt_length_255},
		{"alarm_gt_length_255_does_not_overflow", alarm_gt_length_255},
		{"alarm_text_longer_than_record_does_not_overflow", alarm_text_longer_than_record},
		{"dalarm_true_length_255_does_not_overflow", dalarm_true_length_255},
		{"dalarm_false_length_255_does_not_overflow", dalarm_false_length_255},
		{"alarm_without_comparison_marker_does_not_crash_or_overflow", alarm_without_comparison_marker},
	};
	size_t i;
	int failed = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
		failed |= run_case(&cases[i]);
	return failed ? 1 : 0;
}
