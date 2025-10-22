#pragma once
#include <windows.h>

#define DR0TRACE_CFG_MAGIC 0x44523030u // 'DR00'

enum class TraceMode : unsigned int { Auto=0, Hw=1, Guard=2 };

struct ConfigBlock {
    unsigned int magic;
    unsigned int version;       // 1
    wchar_t pipeName[256];      // \\.\pipe\dr0trace-XXXX
    unsigned int stackDepth;    // 0..62
    TraceMode mode;             // Auto/Hw/Guard
    unsigned int quotaPerThreadPerSec; // events/sec
    unsigned int exportCount;
    wchar_t exports[16][64];    // MOD!FUNC
    unsigned int addrCount;
    void* addrs[16];            // direct addresses (in target process space)
};
static_assert(sizeof(ConfigBlock) <= 4096, "ConfigBlock too big");
