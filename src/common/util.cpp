#include <windows.h>
#include <string>
#include <vector>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <mutex>
#include "../../include/dr0trace/config.h"

#pragma comment(lib, "dbghelp.lib")

// left intentionally empty for now; placeholder for shared helpers if needed.
// actual util functions are implemented directly in modules to avoid unnecessary coupling.
