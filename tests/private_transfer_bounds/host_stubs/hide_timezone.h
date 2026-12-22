/* libc declares timezone as long. The firmware declares its own int16_t timezone. */
#define timezone libc_timezone_hidden
#include <time.h>
#undef timezone
