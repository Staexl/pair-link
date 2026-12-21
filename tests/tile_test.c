#include "switch.h"
#include <assert.h>
#include <string.h>
typedef struct {u64 application_id;} NsApplicationRecord;
typedef struct {struct {struct {char name[512];} lang[16];} nacp;} NsApplicationControlData;
enum {NsApplicationControlSource_StorageOnly=2};
static int mode, scans, reads, exits;
static Result nsInitialize(void) {return mode==1;}
static void nsExit(void) {++exits;}
static Result nsListApplicationRecord(NsApplicationRecord *out,s32 count,s32 start,s32 *n) {
    assert(count==32 && start==32*scans++);
    if (mode==2) return 9;
    if (mode==3) {*n=33;return 0;}
    *n=start==64?0:32;
    for (int i=0; i<*n; i++) out[i].application_id=0x05815FE720A7C001ULL;
    if (start==32 && mode!=4) out[15].application_id=0x05815FE720A7C000ULL;
    return 0;
}
static Result nsCountApplicationContentMeta(u64 id,s32 *n) {
    assert(id==0x05815FE720A7C000ULL);
    *n=mode==5?0:1;
    return mode==6;
}
static Result nsGetApplicationControlData(int source,u64 id,NsApplicationControlData *data,size_t n,u64 *bytes) {
    ++reads;
    assert(source==2 && id==0x05815FE720A7C000ULL);
    *bytes=mode==7?1:n;
    if (mode!=8) strcpy(data->nacp.lang[1].name,"Pair Link");
    if (mode==9) strcpy(data->nacp.lang[2].name,"Pair Link Plus");
    return mode==10;
}
#include "../bridge/tile_check.h"
int main(void) {
    TileState expected[]={TILE_MATCH,TILE_ERROR,TILE_ERROR,TILE_ERROR,TILE_ABSENT,
        TILE_EMPTY,TILE_ERROR,TILE_NO_LABEL,TILE_NO_LABEL,TILE_DIFFERENT,TILE_NO_LABEL};
    for (mode=0;mode<=10;mode++) {
        exits=scans=reads=0;
        TileCheck t=inspect_tile();
        assert(t.state==expected[mode] && exits==(mode!=1));
        assert(reads==(mode==0 || mode>=7));
        Screen screen={0};
        tile_screen(&screen,t);
        assert(strstr(screen.line1,"05815FE720A7C000") && !strcmp(screen.secondary,"Back"));
    }
    puts("PASS: 11 read-only HOME tile cases, scoped ID, pagination, names, service errors and missing data");
}
