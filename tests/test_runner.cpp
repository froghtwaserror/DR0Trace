#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include "../include/dr0trace/config.h"

int main(){
    ConfigBlock c{}; c.magic=DR0TRACE_CFG_MAGIC; c.version=1; c.stackDepth=16; c.mode=TraceMode::Auto;
    assert(c.magic==0x44523030);
    printf("ok\n");
    return 0;
}
