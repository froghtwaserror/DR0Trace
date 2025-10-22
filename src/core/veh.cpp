#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <string>
#include <vector>
#include <atomic>
#include <sstream>
#include <iomanip>
#include <mutex>
#include "../../include/dr0trace/trace.h"
#include "../../include/dr0trace/log_writer.h"

static std::atomic<LPVOID> g_handler{nullptr};
static std::mutex g_log_mx;
static TraceState* g_state = nullptr;
static PipeWriter g_writer;

static std::string hex64(uint64_t v){ std::ostringstream o; o<<"0x"<<std::hex<<std::nouppercase<<v; return o.str(); }

static std::string mod_and_off(void* addr) {
    HMODULE mod=nullptr;
    wchar_t name[MAX_PATH]=L"";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)addr, &mod)) {
        GetModuleFileNameW(mod, name, MAX_PATH);
    }
    std::ostringstream o;
    o<< (name[0]? std::string("mod=\"")+std::string((char*)name, (char*)name + wcslen(name)*sizeof(wchar_t)) : "mod=\"\"");
    return "";
}

static void json_event(uint64_t ts, const char* type, void* pc, unsigned long tid, const std::vector<void*>& stack, unsigned long drops, std::string& out){
    HMODULE mod=nullptr;
    wchar_t mpath[MAX_PATH]=L"";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)pc, &mod)) {
        GetModuleFileNameW(mod, mpath, MAX_PATH);
    }
    uintptr_t off = (uintptr_t)pc - (uintptr_t)mod;
    std::ostringstream o;
    o<<"{";
    o<<"\"version\":1";
    o<<",\"ts_qpc\":"<<ts;
    o<<",\"pid\":"<<GetCurrentProcessId();
    o<<",\"tid\":"<<tid;
    o<<",\"type\":\""<<type<<"\"";
    o<<",\"addr\":\""<<hex64((uint64_t)(uintptr_t)pc)<<"\"";
    o<<",\"mod\":\"";
    for (size_t i=0;i<wcslen(mpath);++i){ wchar_t c=mpath[i]; if (c<128) o<<(char)c; else o<<'?'; }
    o<<"\"";
    o<<",\"off\":\""<<hex64((uint64_t)off)<<"\"";
    o<<",\"drops\":"<<drops;
    o<<",\"stack\":[";
    for (size_t i=0;i<stack.size();++i){ if (i) o<<","; o<<"\""<<hex64((uint64_t)(uintptr_t)stack[i])<<"\""; }
    o<<"]}";
    out = o.str();
}

static ULONG64 qpc(){
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return (ULONG64)c.QuadPart;
}

static bool is_target(void* pc, bool* viaHw){
    for (auto& t : g_state->addrs){
        if (t.addr == pc){ if (viaHw) *viaHw = t.viaHw; return true; }
    }
    return false;
}

static USHORT capture_stack(void** frames, USHORT max){
    // Skip this frame + VEH trampoline
    return RtlCaptureStackBackTrace(2, max, frames, NULL);
}

static LONG CALLBACK VehHandler(PEXCEPTION_POINTERS ep) {
    auto code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_SINGLE_STEP && code != EXCEPTION_GUARD_PAGE) return EXCEPTION_CONTINUE_SEARCH;

    void* pc = (void*)ep->ContextRecord->Rip;
    bool viaHw=false;
    if (!is_target(pc, &viaHw)) {
        if (code == EXCEPTION_GUARD_PAGE) {
            // re-arm guard after single-step
            ep->ContextRecord->EFlags |= 0x100; // TF
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Rate limiting per-thread
    static thread_local unsigned long count=0;
    static thread_local ULONG64 last_sec=0;
    ULONG64 now = qpc();
    static LARGE_INTEGER fq=[]{ LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    ULONG64 sec = now / (ULONG64)fq.QuadPart;
    if (sec != last_sec){ last_sec = sec; count = 0; }
    count++;
    unsigned long drops = 0;
    if (g_state->cfg.quotaPerThreadPerSec && count > g_state->cfg.quotaPerThreadPerSec){
        drops = ++g_state->drops;
        // still count but don't log
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    void* frames[64]; USHORT n = capture_stack(frames, (USHORT)min<ULONG>(g_state->cfg.stackDepth, 64));
    std::vector<void*> stack; stack.reserve(n);
    for (USHORT i=0;i<n;i++) stack.push_back(frames[i]);

    std::string line;
    json_event(now, code==EXCEPTION_SINGLE_STEP? (viaHw? "hw":"step"): "guard", pc, GetCurrentThreadId(), stack, drops, line);

    {
        std::lock_guard<std::mutex> lk(g_log_mx);
        g_writer.write_line(line);
    }

    if (code == EXCEPTION_GUARD_PAGE) {
        ep->ContextRecord->EFlags |= 0x100; // TF to re-arm guard on next single-step
    }
    ep->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

bool LoadConfig(ConfigBlock& out){
    wchar_t name[64];
    swprintf(name, 64, L"Local\\DR0TRACE_CFG_%lu", GetCurrentProcessId());
    HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (!h) return false;
    auto p = (ConfigBlock*)MapViewOfFile(h, FILE_MAP_READ, 0,0,4096);
    if (!p) { CloseHandle(h); return false; }
    if (p->magic != DR0TRACE_CFG_MAGIC || p->version != 1){ UnmapViewOfFile(p); CloseHandle(h); return false; }
    out = *p;
    UnmapViewOfFile(p); CloseHandle(h);
    return true;
}

bool ResolveExports(const ConfigBlock& cfg, std::vector<void*>& out){
    for (unsigned i=0;i<cfg.exportCount;i++){
        const wchar_t* spec = cfg.exports[i];
        const wchar_t* bang = wcschr(spec, L'!');
        if (!bang) continue;
        std::wstring mod(spec, bang - spec);
        std::wstring fn(bang + 1);
        HMODULE hMod = GetModuleHandleW(mod.c_str());
        if (!hMod) hMod = LoadLibraryW(mod.c_str());
        if (!hMod) continue;
        FARPROC p = GetProcAddress(hMod, std::string(fn.begin(), fn.end()).c_str());
        if (p) out.push_back((void*)p);
    }
    for (unsigned i=0;i<cfg.addrCount;i++){
        if (cfg.addrs[i]) out.push_back(cfg.addrs[i]);
    }
    return !out.empty();
}

bool InitLogging(TraceState& st){
    // pipe inside st.cfg.pipeName
    return g_writer.open(st.cfg.pipeName);
}

static bool set_guard(void* addr){
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(addr, &mbi, sizeof(mbi))) return false;
    DWORD old=0;
    return VirtualProtect(mbi.BaseAddress, mbi.RegionSize, (mbi.Protect|PAGE_GUARD)&~PAGE_NOACCESS, &old)!=0;
}

static bool apply_hw_for_thread(HANDLE th, const std::vector<void*>& addrs, bool& anyConflict){
    CONTEXT ctx{}; ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (!GetThreadContext(th, &ctx)) return false;
    // check conflicts
    if (ctx.Dr7 & 0xFF){ anyConflict = true; return true; } // someone already uses DR0..3
    // Fill up to 4
    size_t n = min<size_t>(4, addrs.size());
    if (n>=1) ctx.Dr0 = (DWORD64)(uintptr_t)addrs[0];
    if (n>=2) ctx.Dr1 = (DWORD64)(uintptr_t)addrs[1];
    if (n>=3) ctx.Dr2 = (DWORD64)(uintptr_t)addrs[2];
    if (n>=4) ctx.Dr3 = (DWORD64)(uintptr_t)addrs[3];
    // Dr7: enable L0..L(n-1)
    ctx.Dr7 = 0;
    for (size_t i=0;i<n;i++){
        ctx.Dr7 |= (1ull << (i*2)); // Lx
        // RW = 00 (exec), LEN = 00 (1 byte) -> leave zeros
    }
    return SetThreadContext(th, &ctx)!=0;
}

static void enumerate_threads_and_apply(const std::vector<void*>& hwAddrs, bool& conflict){
    DWORD pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap==INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te{}; te.dwSize = sizeof(te);
    if (!Thread32First(snap, &te)){ CloseHandle(snap); return; }
    do{
        if (te.th32OwnerProcessID != pid) continue;
        HANDLE th = OpenThread(THREAD_SET_CONTEXT|THREAD_GET_CONTEXT|THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!th) continue;
        SuspendThread(th);
        bool any=false;
        apply_hw_for_thread(th, hwAddrs, any);
        conflict |= any;
        ResumeThread(th);
        CloseHandle(th);
    } while (Thread32Next(snap, &te));
    CloseHandle(snap);
}

bool InstallHandlers(TraceState& st){
    g_state = &st;
    auto h = AddVectoredExceptionHandler(1, VehHandler);
    if (!h) return false;
    g_handler.store(h);

    // Resolve exports + addresses
    std::vector<void*> all;
    ResolveExports(st.cfg, all);
    for (auto* p : all) {
        TargetAddr t{p, false};
        st.addrs.push_back(t);
    }
    // select hw vs guard
    std::vector<void*> hw;
    for (size_t i=0;i<st.addrs.size();++i){
        if (hw.size()<4) { hw.push_back(st.addrs[i].addr); st.addrs[i].viaHw = true; }
        else { set_guard(st.addrs[i].addr); st.addrs[i].viaHw = false; }
    }
    bool conflict=false;
    if (!hw.empty() && (st.cfg.mode==TraceMode::Hw || st.cfg.mode==TraceMode::Auto)){
        enumerate_threads_and_apply(hw, conflict);
        st.hwInUse = !conflict;
        if (conflict){
            // downgrade to guard
            for (auto& t : st.addrs){ t.viaHw=false; set_guard(t.addr); }
            // status event
            std::string line;
            std::vector<void*> empty;
            json_event(qpc(), "status", (void*)0, GetCurrentThreadId(), empty, 0, line);
            std::lock_guard<std::mutex> lk(g_log_mx); g_writer.write_line(line);
        }
    } else {
        for (auto& t : st.addrs){ t.viaHw=false; set_guard(t.addr); }
    }
    return true;
}

void UninstallHandlers(){
    auto h = g_handler.load();
    if (h){ RemoveVectoredExceptionHandler(h); g_handler.store(nullptr); }
}
