#include <windows.h>
#include <stdio.h>

int wmain(){
    wprintf(L"target_app: calling Sleep(100)...\n");
    for (int i=0;i<5;i++){ Sleep(100); }
    wprintf(L"done\n");
    return 0;
}
