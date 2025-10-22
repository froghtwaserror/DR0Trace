#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include "config.h"

struct TargetAddr {
    void* addr;
    bool viaHw;
};

struct TraceState {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    ConfigBlock cfg{};
    std::vector<TargetAddr> addrs;
    bool hwInUse = false;
    unsigned long drops = 0;
};

bool LoadConfig(ConfigBlock& out);
bool ResolveExports(const ConfigBlock& cfg, std::vector<void*>& out);
bool InitLogging(TraceState& st);
bool InstallHandlers(TraceState& st);
void UninstallHandlers();
