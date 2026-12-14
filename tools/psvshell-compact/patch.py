#!/usr/bin/env python3
"""Replace original PSVshell overlays, retaining upstream module and clock/profile logic."""
from pathlib import Path
import re,sys
root=Path(sys.argv[1])
here=Path(__file__).resolve().parent
def read(path): return (root/path).read_text()
def write(path,s): (root/path).write_text(s)
def replace(s,a,b):
    assert s.count(a)==1, f"Unexpected upstream source: {a[:100]}"
    return s.replace(a,b,1)
s=read("src/main.c")
s=replace(s,'#include "gui.h"','#include "gui.h"\n#include "gpu_activity.h"')
s=replace(s,"bool ksceSblAimgrIsGenuineDolce();","int ksceSblAimgrIsGenuineDolce(void);")
a=s.index("static void psvs_input_check(")
b=s.index("int ksceDisplaySetFrameBufInternal_patched",a)
s=s[:a]+"static unsigned hud_hook_busy;\n\n"+s[b:]
a=s.index("    psvs_gui_mode_t mode = psvs_gui_get_mode();")
b=s.index("DISPLAY_HOOK_RET:",a)
s=s[:a]+"""    if (!__atomic_exchange_n(&hud_hook_busy,1,__ATOMIC_ACQUIRE)) {
        if (psvs_gui_get_mode() == PSVS_GUI_MODE_OSD) {
            psvs_perf_calc_fps();
            psvs_perf_poll_memory();
            psvs_gui_compact(pParam);
        } else {
            psvs_gui_restore(pParam);
        }
        __atomic_store_n(&hud_hook_busy,0,__ATOMIC_RELEASE);
    }

"""+s[b:]
s,n=re.subn(r"^DECL_FUNC_HOOK_PATCH_CTRL\([1-8],.*\)\n","",s,flags=re.M)
assert n==8
for i in range(1,9):
    s,n=re.subn(r"g_hooks\["+str(i)+r"\]\s*=\s*taiHookFunctionExportForKernel\([^;]*;",f"g_hooks[{i}] = -1;",s)
    assert n==1,i
a=s.index("        bool fb_or_mode_changed")
b=s.index("        ksceKernelDelayThread(50 * 1000);",a)
s=s[:a]+"""        bool visible=psvs_gui_get_mode() == PSVS_GUI_MODE_OSD;
        if (visible) psvs_perf_poll_cpu();
        psvs_gpu_poll(visible);

"""+s[b:]
# Control and optional GPU sampling use 10 ms; metrics published every 1000 ms.
s=replace(s,"        ksceKernelDelayThread(50 * 1000);","        ksceKernelDelayThread(10 * 1000);")
s=replace(s,"    psvs_gui_init();","    psvs_gui_init();\n    psvs_gpu_init();")
write("src/main.c",s)
write("src/gpu_activity.c",(here/"gpu_activity.c").read_text())
write("src/gpu_activity.h",(here/"gpu_activity.h").read_text())
s=read("CMakeLists.txt")
s=replace(s,"  src/perf.c","  src/perf.c\n  src/gpu_activity.c")
write("CMakeLists.txt",s)
write("src/gui.c",(here/"hud.c").read_text())
write("src/gui.h",(here/"hud.h").read_text())
s=read("src/perf.c")
s=replace(s,'#include "main.h"','#include "main.h"\n#include "gui.h"\n#include <string.h>')
a=s.index("#define SECOND")
b=s.index("void psvs_perf_poll_batt()",a)
s=s[:a]+"""static SceUInt32 g_perf_tick_last;
static SceKernelSysClock g_perf_idle_clock_last[4];
static psvs_memory_t g_perf_memusage;
static psvs_battery_t g_perf_batt;
"""+(here/"telemetry.inc").read_text()+s[b:]
write("src/perf.c",s)
s=read("src/perf.h")
s=replace(s,"int psvs_perf_get_fps();","int psvs_perf_get_fps();\nuint32_t psvs_perf_get_cpu_snapshot(void);\nunsigned psvs_perf_get_frametime(void);\nunsigned psvs_perf_get_history(unsigned *out,unsigned cap);")
write("src/perf.h",s)
print("PSVshell: single HUD, per-frame timing, original OC/profile core retained.")
