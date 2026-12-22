#pragma once
#include "rs_internal.h"
#define exit rs_exit
#define _exit rs_exit
#define getenv rs_getenv
#define setenv rs_setenv
#define unsetenv rs_unsetenv
#define kill(pid, sig) (-1)
