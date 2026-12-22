/* Keep glibc's timezone out of the way of the firmware's panel timezone. */
#define timezone libc_timezone
#include <time.h>
#undef timezone
#define timezone temco_panel_timezone
