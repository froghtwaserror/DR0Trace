#include "../../include/dr0trace/log_writer.h"
#include <windows.h>
#include <string>

bool PipeWriter::open(const std::wstring& pipe) {
    h_ = CreateFileW(pipe.c_str(), GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    return h_ != INVALID_HANDLE_VALUE;
}
bool PipeWriter::write_line(const std::string& line) {
    if (h_==INVALID_HANDLE_VALUE) return false;
    DWORD wr=0; BOOL ok = WriteFile(h_, line.data(), (DWORD)line.size(), &wr, NULL);
    if (!ok) return false;
    static const char nl = '\n';
    WriteFile(h_, &nl, 1, &wr, NULL);
    return true;
}
void PipeWriter::close() {
    if (h_!=INVALID_HANDLE_VALUE) { CloseHandle(h_); h_=INVALID_HANDLE_VALUE; }
}
