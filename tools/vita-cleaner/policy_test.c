#include <assert.h>
#include "policy.h"
#include "apps_policy.h"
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
 assert(!name_ok(".."));assert(!name_ok("foo/bar"));assert(app_id("VITAAPP01"));assert(!app_id("../APP123"));assert(protected_id("CGCL00001"));assert(protected_id("NPXS10001"));assert(data_id("ux0:/data/PCSA12345"));assert(!data_id("ux0:/data/PCSA12345/save"));assert(!data_id("ux0:/user/PCSA12345"));assert(!data_id("ux0:/data/VITASHELL"));return 0;
}
