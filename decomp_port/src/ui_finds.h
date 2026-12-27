#pragma once
#include <stdint.h>
#include <string.h>

/* Indexed from each US stage's Obj_spawn_tbl_set and STAGE_TABLE_3C0/50.
 * Offsets are relative to 80100000. Read before the overlay relocates.
 * stcom09 and stcom21 (including st04/st0d variants) give permanent
 * rewards only for work_1 > 1 and work_2 != -1. No script or drop guesses. */
typedef struct {
    uint8_t stage, rooms;
    uint32_t spawns, handlers, primary, secondary;
} FindLayout;
static const FindLayout find_layouts[]={
    {0x00, 5,0x1ab3c,0x1a4d0,0x068a8,0},
    {0x04, 6,0x0aa84,0x0a808,0x08fe0,0x09b28},
    {0x05, 5,0x2dfb8,0x2dc30,0x28ad0,0x29618},
    {0x08, 6,0x1262c,0x1234c,0x0e028,0x0eb70},
    {0x09, 9,0x1d488,0x1ccbc,0x09ed4,0},
    {0x0d, 6,0x0c0d4,0x0bf30,0x09fd4,0x0ab1c},
    {0x0e, 3,0x0fc8c,0x0f508,0x01224,0},
    {0x10, 6,0x0f58c,0x0f2f0,0x0cc10,0x0d758},
    {0x13,14,0x16af0,0x1607c,0x0b924,0},
    {0x14, 5,0x14c64,0x144f4,0x08028,0},
    {0x1a,17,0x2e0e0,0x2d648,0x0c96c,0},
    {0x1d, 6,0x14798,0x140a4,0x12fd0,0}
};
typedef struct { int stage,room_count; uint32_t rooms[128],value[128]; uint8_t money[128],source[128]; } FindIndex;
enum { FIND_PART, FIND_MATERIAL, FIND_GEAR, FIND_ITEM, FIND_ZENNY, FIND_TYPES };
typedef struct {
    int found,total,left,room_total,items,item_total;
    uint8_t collected[FIND_TYPES],available[FIND_TYPES];
} FindCount;

/* US pickup IDs use item table offsets, independent of the save flag
 * that marks a particular container opened. Count caches, not currency. */
static int find_type(const FindIndex *idx,int i){
    if(idx->money[i])return FIND_ZENNY;
    uint32_t v=idx->value[i];
    if(v<0x20)return FIND_PART;
    if(v>=0x58 && v<=0x7c)return FIND_MATERIAL;
    if(v<=0x3d)return FIND_GEAR;
    return FIND_ITEM;
}

static uint32_t find_offset(const uint8_t *data,uint32_t size,uint32_t off){
    uint32_t value;
    if(size<4 || off>size-4 || (off&3))return 0;
    memcpy(&value,data+off,4);
    value-=0x80100000u;
    return value<size && !(value&3)?value:0;
}

static void index_finds(FindIndex *idx,int stage,const uint8_t *data,uint32_t size){
    memset(idx,0,sizeof(*idx));
    idx->stage=-1;
    const FindLayout *l=NULL;
    for(unsigned i=0;i<sizeof(find_layouts)/sizeof(*l);i++)
        if(find_layouts[i].stage==stage)l=&find_layouts[i];
    if(!l || size>0x100000 || size<l->spawns+l->rooms*4)return;
    for(int room=0;room<l->rooms;room++){
        uint32_t at=find_offset(data,size,l->spawns+room*4);
        if(!at || at>=l->spawns)return;
        for(int i=0;;i++,at+=20){
            if(i>=128 || at>=l->spawns)return;
            const uint8_t *e=data+at;
            if(e[0]==255)break;
            if(at+20>l->spawns)return;
            if(e[3] || e[8]>=128 || e[9]<2 || e[10]==255)continue;
            if(l->secondary ? (e[1]!=0xe0 || (e[2]!=25 && e[2]!=28))
                            : (e[1]!=0x20 || e[2]!=53 || e[4]))continue;
            uint32_t fn=find_offset(data,size,l->handlers+e[2]*4);
            if(!l->secondary)fn=fn?find_offset(data,size,fn):0;
            if(!fn || (fn!=l->primary && fn!=l->secondary))return;
            idx->rooms[e[8]]|=1u<<room;
            int id=e[8];
            idx->money[id]=(e[9]&0x80)!=0;
            idx->value[id]=idx->money[id]?(((e[9]&127)*256u+e[10])*10u):e[10];
            idx->source[id]=e[1]==0x20?0:e[2]==25?1:2;
        }
    }
    idx->room_count=l->rooms;
    idx->stage=stage;
}

/* US stage reward IDs, deduplicated across rooms. */
static const uint8_t global_rewards[]={
    1,2,3,4,5,7,9,10,13,14,15,17,22,23,25,27,
    64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,
    84,85,86,87,88,89,90,91,92,93,94,95,96,97,98,99,100,101,102
};
/* The item shop also uses 580..5ff for its stock. Those bits alone
 * are NOT acquisition history. Keep the US slot map and test it against
 * SUPPORT.BIN and ROCK_NEO.EXE in the disc-backed regression. */
enum {
    FINDS_WORLD, PARTS_WORLD, ARMS_WORLD, MATERIALS_WORLD, GEAR_WORLD,
    QUESTS_WORLD, DONATIONS_WORLD, GAMES_WORLD, UPGRADES_WORLD, STORY_WORLD,
    CHECK_GROUPS
};
enum { DISC_FINDS=sizeof(global_rewards)+32+1, GLOBAL_TOTAL=DISC_FINDS+31+12+37+29+14+8+5+14+13 };
static const uint8_t check_limits[CHECK_GROUPS]={DISC_FINDS,31,12,37,29,14,8,5,14,13};
typedef struct { int done[CHECK_GROUPS],total,limit; } Checklist;
typedef struct {
    int life_max,capacity,restored;
    uint8_t levels[12][5];
} ProgressState;

static int checked_flag(const uint8_t *flags,int id){
    return !!(flags[id>>3]&(128u>>(id&7)));
}
static int count_range(const uint8_t *f,int first,int n){
    int count=0;
    for(int i=0;i<n;i++)count+=checked_flag(f,first+i);
    return count;
}

/* One row per SUPPORT combo, in the order used by func_801DB43C.
 * The script sets the result and clears the pending bit when delivered.
 * Recipe inputs are consecutive from 559 through 57c. */
typedef struct {uint16_t result; uint8_t size;} Recipe;
static const Recipe recipes[]={
    {0x4c3,1},{0x4c5,1},{0x4c2,1},{0x4cc,2},{0x4c7,3},{0x4ca,1},
    {0x4c4,1},{0x4c8,1},{0x4c9,2},{0x4c6,3},{0x4cd,3},{0x521,1},
    {0x520,1},{0x522,2},{0x526,1},{0x514,3},{0x51c,1},{0x51b,1},
    {0x51a,1},{0x518,2},{0x515,2},{0x516,2}
};
/* Count nonzero purchase prices in each of the five SUPPORT columns. */
static const uint8_t max_levels[12][5]={
    {2,3,1,2,2},{2,1,3,0,0},{2,2,0,0,0},{1,3,2,2,0},
    {2,2,1,0,2},{0,1,2,0,3},{3,3,3,3,3},{2,2,3,0,0},
    {1,2,2,0,0},{1,2,0,0,0},{0,3,0,0,1},{3,3,2,0,0}
};
static Checklist global_count(const uint8_t *f,const ProgressState *state){
    Checklist c={0};
    int *d=c.done;
    for(unsigned i=0;i<sizeof(global_rewards);i++)
        d[FINDS_WORLD]+=checked_flag(f,0x400+global_rewards[i]);
    d[FINDS_WORLD]+=count_range(f,0x320,32)+checked_flag(f,0x34a);
    /* 510 is a mode-specific starting bonus. Never require it or allow
     * it to substitute for a missing part in a regular playthrough. */
    /* 590 persists after selling 510. Ordinary shop stock never sets it. */
    c.limit=GLOBAL_TOTAL+(checked_flag(f,0x510)||checked_flag(f,0x590));
    d[PARTS_WORLD]=count_range(f,0x500,32);
    for(int w=0;w<12;w++)if(checked_flag(f,0x4c2+w)){
        d[ARMS_WORLD]++;
        d[UPGRADES_WORLD]+=!memcmp(state->levels[w],max_levels[w],5);
    }
    d[UPGRADES_WORLD]+=(state->life_max==160)+(state->capacity==99);
    /* 527 is granted on boot. 53e/53f are unused. */
    d[GEAR_WORLD]=count_range(f,0x520,7)+count_range(f,0x528,22);
    d[MATERIALS_WORLD]=checked_flag(f,0x558)||checked_flag(f,0x4cb);
    int id=0x559;
    for(unsigned r=0;r<sizeof(recipes)/sizeof(*recipes);r++){
        int result=recipes[r].result;
        int made=checked_flag(f,result)||checked_flag(f,0x2f4+r);
        /* Developed parts can be sold. Only these recipe-specific stock
         * bits are set exclusively by receiving the corresponding part. */
        if(result>=0x500 && result<0x520)made|=checked_flag(f,result+0x80);
        for(int j=0;j<recipes[r].size;j++,id++)
            d[MATERIALS_WORLD]+=made||checked_flag(f,id);
    }
    d[DONATIONS_WORLD]=count_range(f,0x38,8);
    d[GAMES_WORLD]=count_range(f,0x201,3)+count_range(f,0x314,2);
    /* Separate accepted jobs from successful conclusions. 206 can
     * also mean a timeout. Both completed robbery branches are valid. */
    int q=checked_flag(f,0x205)&&checked_flag(f,0x207);
    q+=checked_flag(f,0x211);
    q+=checked_flag(f,0x213)&&checked_flag(f,0x214);
    q+=checked_flag(f,0x21b);
    q+=checked_flag(f,0x234);
    q+=checked_flag(f,0x37);
    q+=checked_flag(f,0x2f);
    q+=checked_flag(f,0x52c)&&state->restored;
    q+=count_range(f,0x1e0,3);
    /* Three trades clear the offered items. Their pending bits clear
     * again on pickup, leaving the awarded items or their successors. */
    q+=checked_flag(f,0x21d)||checked_flag(f,0x54c)||checked_flag(f,0x39);
    q+=checked_flag(f,0x21e)||checked_flag(f,0x569)||checked_flag(f,0x2fe)||checked_flag(f,0x4cd);
    q+=checked_flag(f,0x21f)||checked_flag(f,0x571)||checked_flag(f,0x303)||checked_flag(f,0x514)||checked_flag(f,0x594);
    d[QUESTS_WORLD]=q;
    /* Persistent encounter and gate milestones. 055 is the ending
     * transition. 05f is a temporary interaction and is excluded. */
    d[STORY_WORLD]=count_range(f,0x50,13);
    for(int i=0;i<CHECK_GROUPS;i++)c.total+=d[i];
    return c;
}
static int completion_tenths(Checklist c){
    return c.limit>0?1000*c.total/c.limit:0;
}

/* Resolve the first missing entry in a category, preferring this room.
 * Row offsets include collected entries so pagination stays consistent. */
static int category_target(const FindIndex *idx,int stage,int room,int type,
                           const uint8_t *flags,int *page){
    if(idx->stage!=stage || (unsigned)idx->room_count>32 ||
       (unsigned)room>=(unsigned)idx->room_count || (unsigned)type>=FIND_TYPES)return -1;
    for(int n=0;n<idx->room_count;n++){
        int r=(room+n)%idx->room_count,row=0;
        for(int k=0;k<128;k++)if(idx->rooms[k]&(1u<<r)){
            if(find_type(idx,k)==type && !checked_flag(flags,0x400+k)){
                *page=row/4;
                return r;
            }
            row++;
        }
    }
    return -1;
}

/* The save owns progress. One reward can have spawns in multiple rooms. */
static FindCount count_finds(const FindIndex *idx,int stage,int room,const uint8_t *flags){
    FindCount count={0};
    if(idx->stage!=stage || (unsigned)room>=(unsigned)idx->room_count || (unsigned)room>=32)return count;
    for(unsigned i=0;i<128;i++)if(idx->rooms[i]){
        count.total++;
        int taken=(flags[(0x400+i)>>3] & (128u>>(i&7)))!=0;
        count.found+=taken;
        int type=find_type(idx,i);
        count.available[type]++;
        count.collected[type]+=taken;
        if(!idx->money[i]){
            count.item_total++;
            count.items+=taken;
        }
        if(idx->rooms[i] & (1u<<room)){
            count.room_total++;
            count.left+=!taken;
        }
    }
    return count;
}

/* US Moji character encoding. Fixed-length save labels use 4F for
 * padding. The item message table uses an A0 horizontal space command. */
static int find_text(char *out,const uint8_t *src,int n){
    int len=0;
    for(int i=0;i<n && len<40;i++){
        int c=src[i];
        if(c==0x91)break;
        if(c>=0x15 && c<=0x2f && c!=0x29)c='A'+c-0x15-(c>0x29);
        else if(c>=0x30 && c<=0x4a && c!=0x3e)c='a'+c-0x30-(c>0x3e);
        else if(c<10)c+='0';
        else if(c==0x4f)c=' ';
        else if(c==0x52)c='-';
        else if(c==12)c=39;
        else if(c==0xa0 && i+2<n){c=' ';i+=2;}
        else if(c==0x80 || c==0x81)c=c==0x80?'1':'2';
        else return 0;
        out[len++]=(char)c;
    }
    while(len && out[len-1]==' ')len--;
    out[len]=0;
    return len;
}
