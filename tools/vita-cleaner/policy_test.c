#include <assert.h>
#include "policy.h"
int main(void){
 assert(classify("ux0:/data/psp2core-123-GPUCRASH.psp2dmp")==DUMP);
 assert(classify("ur0:/data/test/gpucrash-1.log")==DUMP);
 assert(classify("ux0:/data/appname/old.log")==LOG);
 assert(classify("ux0:/data/appname/cache/image.png")==CACHE);
 assert(classify("ux0:/pkgj/covers/test.jpg")==CACHE);
 assert(classify("ux0:/data/appname/cache/save.db")==NONE);
 assert(classify("ux0:/data/appname/cache/game.pkg")==NONE);
 assert(classify("ux0:/user/00/savedata/old.log")==NONE);
 assert(classify("ux0:/app/ABCD12345/old.log")==NONE);
 assert(classify("ur0:/shell/db/app.db")==NONE);
 assert(classify("ur0:/tai/debug.log")==NONE);
 assert(classify("ux0:/data/game/saves/cache/test.png")==NONE);
 assert(classify("ux0:/bgdl/t/00000001/download.pkg")==NONE);
 assert(task_root("ux0:/bgdl/t/00000001"));
 assert(task_root("ux0:/pkgj/PCSA12345"));
 assert(!task_root("ux0:/bgdl/w/00000001"));
 assert(!task_root("ux0:/pkgj/cache"));
 assert(!task_root("ux0:/pkgj/PCSA12345/anything"));
 assert(!name_ok(".."));assert(!name_ok("foo/bar"));return 0;
}
