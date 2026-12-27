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
typedef struct { int found,total,left,room_total,items,item_total; } FindCount;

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

/* Global checklist, independent of the loaded overlay. The disc regression
 * reconstructs this union from all supported spawn tables. The other bits
 * are the original special weapon menu slots (excluding the starting arm)
 * and the seven distinct location gates in func_8005FDE4. */
static const uint8_t global_rewards[]={
    1,2,3,4,5,7,9,10,13,14,15,17,22,23,25,27,
    64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,
    84,85,86,87,88,89,90,91,92,93,94,95,96,97,98,99,100,101,102
};
static const uint16_t location_flags[]={0x318,0x319,0x31a,0x31b,0x31c,0x31d,0x31f};
enum { GLOBAL_TOTAL=sizeof(global_rewards)+12+sizeof(location_flags)/sizeof(location_flags[0]) };
static int checked_flag(const uint8_t *flags,int id){
    return !!(flags[id>>3]&(128u>>(id&7)));
}
typedef struct { int finds,weapons,locations,total; } Checklist;
static Checklist global_count(const uint8_t *flags){
    Checklist c={0};
    int n=0;
    for(unsigned i=0;i<sizeof(global_rewards);i++)n+=checked_flag(flags,0x400+global_rewards[i]);
    c.finds=n;
    for(int i=2;i<=13;i++)c.weapons+=checked_flag(flags,0x4c0+i);
    for(unsigned i=0;i<sizeof(location_flags)/sizeof(location_flags[0]);i++)c.locations+=checked_flag(flags,location_flags[i]);
    c.total=c.finds+c.weapons+c.locations;
    return c;
}

/* The save owns progress. One reward can have spawns in multiple rooms. */
static FindCount count_finds(const FindIndex *idx,int stage,int room,const uint8_t *flags){
    FindCount count={0};
    if(idx->stage!=stage || (unsigned)room>=(unsigned)idx->room_count || (unsigned)room>=32)return count;
    for(unsigned i=0;i<128;i++)if(idx->rooms[i]){
        count.total++;
        int taken=(flags[(0x400+i)>>3] & (128u>>(i&7)))!=0;
        count.found+=taken;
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
