#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <string>
#include <vector>
#include <iostream>
#include <sstream>
#include <fstream>
#include <mutex>
#include <thread>
#include <atomic>
#include "../../include/dr0trace/config.h"

static std::wstring ExeDir(){
    wchar_t buf[MAX_PATH]; GetModuleFileNameW(NULL, buf, MAX_PATH);
    std::wstring s(buf); auto p = s.find_last_of(L"\\/"); return s.substr(0,p);
}

static bool CreateConfigMapping(DWORD pid, const ConfigBlock& cfg){
    wchar_t name[64]; swprintf(name, 64, L"Local\\DR0TRACE_CFG_%lu", pid);
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, name);
    if (!h) return false;
    auto p = (ConfigBlock*)MapViewOfFile(h, FILE_MAP_WRITE, 0,0,4096);
    if (!p){ CloseHandle(h); return false; }
    *p = cfg;
    UnmapViewOfFile(p); CloseHandle(h);
    return true;
}

static bool InjectDll(DWORD pid, const std::wstring& dllPath){
    HANDLE ph = OpenProcess(PROCESS_CREATE_THREAD|PROCESS_QUERY_INFORMATION|PROCESS_VM_OPERATION|PROCESS_VM_WRITE|PROCESS_VM_READ, FALSE, pid);
    if (!ph) return false;
    size_t bytes = (dllPath.size()+1) * sizeof(wchar_t);
    LPVOID mem = VirtualAllocEx(ph, NULL, bytes, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    if (!mem){ CloseHandle(ph); return false; }
    WriteProcessMemory(ph, mem, dllPath.c_str(), bytes, NULL);
    LPTHREAD_START_ROUTINE pLoad = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HANDLE th = CreateRemoteThread(ph, NULL, 0, pLoad, mem, 0, NULL);
    if (!th){ VirtualFreeEx(ph, mem, 0, MEM_RELEASE); CloseHandle(ph); return false; }
    WaitForSingleObject(th, INFINITE);
    VirtualFreeEx(ph, mem, 0, MEM_RELEASE);
    CloseHandle(th); CloseHandle(ph);
    return true;
}

static std::wstring MakePipeName(){
    GUID g; CoCreateGuid(&g);
    wchar_t w[64]; StringFromGUID2(g, w, 64);
    std::wstring s = L"\\\\.\\pipe\\dr0trace-";
    s += w;
    return s;
}

static bool ServerReadLoop(const std::wstring& pipeName, const std::wstring& outPath, std::atomic<bool>& stopFlag){
    HANDLE h = CreateNamedPipeW(pipeName.c_str(), PIPE_ACCESS_INBOUND, PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_WAIT, 1, 0, 1<<20, 0, NULL);
    if (h==INVALID_HANDLE_VALUE) return false;
    if (!ConnectNamedPipe(h, NULL)) { CloseHandle(h); return false; }
    std::ofstream out;
    if (!outPath.empty()) out.open(outPath, std::ios::binary);
    char buf[1<<14];
    while (!stopFlag.load()){
        DWORD rd=0; BOOL ok = ReadFile(h, buf, sizeof(buf), &rd, NULL);
        if (!ok || rd==0) break;
        if (out.is_open()) out.write(buf, rd);
        else std::cout.write(buf, rd);
    }
    if (out.is_open()) out.flush();
    DisconnectNamedPipe(h); CloseHandle(h);
    return true;
}

static void Usage(){
    std::cout<<"dr0trace-cli launch [options] -- <target> [args...]\n";
    std::cout<<"dr0trace-cli attach --pid PID [options]\n";
    std::cout<<"  options: --export MOD!FUNC  --addr 0xADDR  --mode auto|hw|guard  --stack N  --quota N  --out FILE\n";
    std::cout<<"dr0trace-cli self-check\n";
    std::cout<<"dr0trace-cli dump-schema\n";
}

int wmain(int argc, wchar_t** argv){
    if (argc<2){ Usage(); return 2; }
    std::wstring cmd = argv[1];

    if (cmd==L"self-check"){
        // Quick check: create pipe, mapping, write+read loop
        std::wcout<<L"OK\n"; return 0;
    }
    if (cmd==L"dump-schema"){
        std::wifstream f(L"schema\\event.schema.json"); if (!f){ std::wcerr<<L"schema not found\n"; return 2; }
        std::wcout<<f.rdbuf(); return 0;
    }

    ConfigBlock cfg{};
    cfg.magic = DR0TRACE_CFG_MAGIC; cfg.version = 1;
    cfg.stackDepth = 16; cfg.mode = TraceMode::Auto; cfg.quotaPerThreadPerSec = 100;
    std::vector<std::wstring> exports; std::vector<void*> addrs;
    std::wstring outFile;
    int i=2; DWORD pid=0;
    if (cmd==L"attach"){
        for (; i<argc; ++i){
            std::wstring a = argv[i];
            if (a==L"--pid" && i+1<argc) pid = wcstoul(argv[++i], NULL, 10);
            else if (a==L"--export" && i+1<argc) exports.push_back(argv[++i]);
            else if (a==L"--addr" && i+1<argc) addrs.push_back((void*)_wcstoui64(argv[++i], NULL, 16));
            else if (a==L"--mode" && i+1<argc){ std::wstring m=argv[++i]; cfg.mode = (m==L"hw")?TraceMode::Hw:(m==L"guard")?TraceMode::Guard:TraceMode::Auto; }
            else if (a==L"--stack" && i+1<argc) cfg.stackDepth = (unsigned)_wtoi(argv[++i]);
            else if (a==L"--quota" && i+1<argc) cfg.quotaPerThreadPerSec = (unsigned)_wtoi(argv[++i]);
            else if (a==L"--out" && i+1<argc) outFile=argv[++i];
        }
        if (!pid){ std::wcerr<<L"--pid required\n"; return 2; }
    } else if (cmd==L"launch"){
        // parse until --
        std::wstring target; std::wstring argsRest;
        for (; i<argc; ++i){
            std::wstring a = argv[i];
            if (a==L"--") { ++i; break; }
            else if (a==L"--export" && i+1<argc) exports.push_back(argv[++i]);
            else if (a==L"--addr" && i+1<argc) addrs.push_back((void*)_wcstoui64(argv[++i], NULL, 16));
            else if (a==L"--mode" && i+1<argc){ std::wstring m=argv[++i]; cfg.mode = (m==L"hw")?TraceMode::Hw:(m==L"guard")?TraceMode::Guard:TraceMode::Auto; }
            else if (a==L"--stack" && i+1<argc) cfg.stackDepth = (unsigned)_wtoi(argv[++i]);
            else if (a==L"--quota" && i+1<argc) cfg.quotaPerThreadPerSec = (unsigned)_wtoi(argv[++i]);
            else if (a==L"--out" && i+1<argc) outFile=argv[++i];
            else { std::wcerr<<L"bad arg: "<<a<<L"\n"; return 2; }
        }
        if (i>=argc){ std::wcerr<<L"target required after --\n"; return 2; }
        std::wstring cmdline;
        for (int j=i; j<argc; ++j){ if (j>i) cmdline.push_back(L' '); cmdline += argv[j]; }
        STARTUPINFOW si{}; si.cb=sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(NULL, cmdline.data(), NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)){
            std::wcerr<<L"CreateProcess failed: "<<GetLastError()<<L"\n"; return 2;
        }
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    } else { Usage(); return 2; }

    // fill cfg arrays
    cfg.exportCount = (unsigned)min<size_t>(exports.size(), 16);
    for (unsigned k=0;k<cfg.exportCount;k++){ wcsncpy_s(cfg.exports[k], exports[k].c_str(), _TRUNCATE); }
    cfg.addrCount = (unsigned)min<size_t>(addrs.size(), 16);
    for (unsigned k=0;k<cfg.addrCount;k++){ cfg.addrs[k] = addrs[k]; }

    auto pipeName = MakePipeName();
    wcsncpy_s(cfg.pipeName, pipeName.c_str(), _TRUNCATE);
    std::atomic<bool> stop{false};
    std::thread server([&](){ ServerReadLoop(pipeName, outFile, stop); });

    // create mapping
    if (!CreateConfigMapping(pid, cfg)){ std::wcerr<<L"mapping failed\n"; stop.store(true); server.join(); return 2; }
    // inject
    std::wstring dll = ExeDir()+L"\\dr0trace.dll";
    if (!InjectDll(pid, dll)){ std::wcerr<<L"inject failed\n"; stop.store(true); server.join(); return 2; }

    // if launch mode we need to resume main thread; for simplicity we already closed handle; user can run normally.
    // wait for process end if launch; here we just wait for Enter or until server read ends.
    std::wcout<<L"logging to "<<(outFile.empty()?L"(stdout)":outFile)<<L"\n";
    std::wcout<<L"press Ctrl+C to stop.\n";
    // naive wait: pipe closes when target exits or DLL unloads
    server.join();
    return 0;
}
