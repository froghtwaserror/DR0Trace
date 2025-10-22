#include <windows.h>
#include <string>
#include <thread>
#include "../../include/dr0trace/trace.h"

static DWORD WINAPI Worker(LPVOID){
    TraceState st{};
    if (!LoadConfig(st.cfg)) return 0;
    if (!InitLogging(st)) return 0;
    InstallHandlers(st);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH){
        DisableThreadLibraryCalls(h);
        HANDLE th = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH){
        UninstallHandlers();
    }
    return TRUE;
}
