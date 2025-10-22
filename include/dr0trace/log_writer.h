#pragma once
#include <string>
#include <windows.h>

class PipeWriter {
    HANDLE h_ = INVALID_HANDLE_VALUE;
public:
    bool open(const std::wstring& pipe);
    bool write_line(const std::string& line);
    void close();
    ~PipeWriter(){ close(); }
};
