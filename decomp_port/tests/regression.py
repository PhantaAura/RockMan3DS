"""Run host tests against the production shim. Optional user files are read only."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--save', type=Path, help='Known good PS1 0x1f00 save payload')
parser.add_argument('--build', type=Path)
parser.add_argument('--sd', type=Path, help='Extracted RockMan3DS folder')
args = parser.parse_args()


def section(name, start, end):
    text = (ROOT / 'src' / name).read_text()
    a = text.index(start)
    return text[a:text.index(end, a)]


def run(code, *argv):
    with tempfile.TemporaryDirectory() as temp:
        source = Path(temp) / 'test.c'
        source.write_text('''#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#define psx_logf(...) ((void)0)
''' + code)
        subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-D_POSIX_C_SOURCE=200809L',
                        '-fsanitize=undefined,address', str(source), '-o', 'check'], cwd=temp, check=True)
        subprocess.run(['./check', *argv], cwd=temp, check=True)


pad = 'psx_pad.c'
run('''
typedef unsigned u32;
enum { KEY_L=1, KEY_R=2, KEY_ZL=4, KEY_ZR=8,
       PAD_R2=512, PAD_L2=256, PAD_R1=2048, PAD_L1=1024, PAD_LEFT=128, PAD_RIGHT=32 };
struct { int routine_0,routine_1,flags_BD; } Game_work={3,2}, Player_work[1]={{1,0}};
struct { int active_0,unk00; } D_80098910, Scene_work;
struct { int dx,dy; } cstick;
int Moji_flag,g_3ds_cstick_inv_x,g_3ds_is_n3ds,g_3ds_shoulder_mode,g_cam_cstick_x,
    g_cam_lr_turn,g_ui_center,g_cam_recenter,g_3ds_lockon_toggle,g_3ds_lockon_latched,
    g_3ds_modern_move,look;
void psx_ui_cancel_look(void) { look=0; }
''' + section(pad,'static int player_has_control','int psx_can_save_now') + '''
int buttons(int k,int kdown) {
    int psx=look?PAD_L2:0;
''' + section(pad,'    int cstk_x =','    /* Customizable face') + '''
    return psx;
}
int main(void) {
    look=1;
    assert(buttons(KEY_R,KEY_R)==PAD_R2 && !look);
    Player_work[0].routine_1=14;
    assert(!in_free_gameplay());
    for(int i=0;i<120;i++)assert(buttons(KEY_R,0)==PAD_R2);
    assert(!buttons(0,0));
    g_3ds_lockon_toggle=1;
    assert(buttons(KEY_R,KEY_R)==PAD_R2 && buttons(0,0)==PAD_R2);
    assert(!buttons(KEY_R,KEY_R) && !buttons(0,0));
    assert(buttons(KEY_R,KEY_R)==PAD_R2);
    Game_work.routine_1=6;
    assert(buttons(KEY_R,0)==PAD_R1 && !g_3ds_lockon_latched);
    Game_work.routine_1=2;
    Player_work[0].routine_1=0;
    assert(!buttons(KEY_L,KEY_L) && g_cam_recenter);
    g_3ds_is_n3ds=1;
    assert(buttons(KEY_R,KEY_R)==PAD_R1);
    assert(buttons(KEY_ZR,KEY_ZR)==PAD_R2);
}
''')
print('PASS shoulder hold, toggle, Look conflict, release and transition')

if args.build:
    tiles = (args.build / 'obj_decomp/code_8001F828.o.i').read_text()
    def definition(name):
        return re.search(r'void ' + name + r'\([^;{}]*\)\s*\{.*?^\}',tiles,re.M|re.S)[0]
    span = tiles[tiles.index('static __inline__ int psx_stage_span'):]
    run('''
typedef int sint32;
typedef int8_t sint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint8_t uint8;
typedef struct {int vx,vy,vz;} SVECTOR,VECTOR;
typedef struct {unsigned fog_08;} TILE_WORK;
/* Model header followed by native-width test pointers. */
typedef struct {uint32_t header[6]; uintptr_t lod[6];} STG_MODEL;
typedef struct {STG_MODEL *model;} HD2_ENT;
_Alignas(16) uint8 g_psx_ram[2097152],g_psx_scratchpad[512];
uint32 D_8009886C,D_800BBE50[128];
struct {uint8 b[32];} D_800C0DC0;
int depth,draws;
#define gte_c_ldv0(p)
#define gte_c_rt()
#define gte_c_stlvnl(p) ((p)->vz=depth)
#define gte_c_SetTransVector(p)
#define tile_model_draw(p,v,i) (++draws)
#define tile_model_draw_split(p,v,i) (++draws)
''' + span[:span.index('}')+1] + '\n' + definition('map_tile_draw') +
        '\n' + definition('map_tile_queue_draw') + '''
int main(void) {
    HD2_ENT *hd=(HD2_ENT *)(g_psx_ram+0x139F00);
    STG_MODEL *model=(STG_MODEL *)(g_psx_ram+0x194000);
    assert(!psx_stage_span(g_psx_ram+0x194001,4));
    assert(!psx_stage_span(g_psx_ram+0x193ffc,4));
    assert(psx_stage_span(g_psx_ram+sizeof(g_psx_ram)-4,4));
    depth=0x1246;
    map_tile_draw(65,62,0xa380);
    assert(!draws);
    hd[0].model=model;
    model->lod[1]=(uintptr_t)(g_psx_ram+sizeof(g_psx_ram)-4);
    map_tile_draw(65,62,0xa380);
    assert(!draws);
    model->lod[0]=model->lod[1]=(uintptr_t)(g_psx_ram+0x195000);
    map_tile_draw(65,62,0xa380);
    assert(draws==1);
    depth=50;
    map_tile_draw(65,62,0xa384);
    map_tile_draw(65,62,0xa380);
    map_tile_queue_draw();
    assert(draws==2);
}
''')
    print('PASS missing HD2 model, truncated LOD and queued tile recovery')

gpu = 'psx_gpu.c'
run('''
typedef struct { unsigned key, window, page_gen, clut_gen, last_frame, valid; } TexCacheEntry;
static unsigned g_window, g_pass=4;
''' + section(gpu, 'static bool tex_reusable', 'static int resolve_tex_slot') +
    section(gpu, 'static inline int window_coord', 'static volatile VSYNC_FUNC') + '''
int main(void) {
    TexCacheEntry e = {1,0,2,3,4,1};
    assert(tex_reusable(&e,1,2,3));
    assert(!tex_reusable(&e,1,2,4));
    assert(!tex_reusable(&e,1,3,3));
    ++g_pass;
    assert(tex_reusable(&e,1,3,3));
    g_window = 3;
    assert(!tex_reusable(&e,1,2,3));
    for (int i=0; i<256; ++i) {
        assert(window_coord(i,0,0)==i);
        assert(window_coord(i,28,8)==64+(i%32));
    }
}
''')
print('PASS texture lifetime, palette changes, texture windows')

snd = 'psx_snd.c'
run('''
#define MAX_SEQ_SLOTS 8
#define MAX_SEP_SUBSEQS 16
static uint8_t g_psx_ram[2 * 1024 * 1024];
typedef uint32_t u_long;
''' + section(snd,'/* --- PS1 SEQ / SEP MIDI Sequencer','static void seq_stop_voices') +
    section(snd,'static int alloc_seq_slot','void SsSeqPlay') +
    section(snd,'short SsSepOpen','void SsSepPlay') + '''
int main(void) {
    uint8_t *p = g_psx_ram + sizeof(g_psx_ram) - 20;
    memcpy(p, "pQES", 4);
    for (int i=0; i<MAX_SEQ_SLOTS+1; ++i) {
        assert(SsSeqOpen(NULL,0)==-1);
        assert(SsSepOpen((u_long *)p,0,1)==-1);
        p[18]=255;
        assert(SsSepOpen((u_long *)p,0,1)==-1);
        p[18]=0;
    }
    p[18]=1;
    p[19]=7;
    assert(SsSepOpen((u_long *)p,0,2)==0);
    assert(g_seqs[0].sub[0].wait_ticks==7 && !g_seqs[0].sub[1].valid);
    assert(SsSeqOpen((u_long *)p,0)==1);
    SeqTrack track = {0};
    track.start = g_psx_ram + 64;
    track.end = track.start + 8;
    g_psx_ram[64] = 12;
    track.valid = 1;
    seq_track_reset(&track);
    assert(track.valid && track.wait_ticks == 12 && track.cur == track.start + 1);
    assert(track.ch_vol[0] == 127 && track.ch_pan[15] == 64);
    track.start = track.end = g_psx_ram + sizeof(g_psx_ram);
    track.playing = 1;
    seq_track_reset(&track);
    assert(!track.valid && !track.playing && !track.cur);
    track.valid = 1;
    track.start = track.end = NULL;
    seq_track_reset(&track);
    assert(!track.valid && !track.playing && track.wait_ticks == 0);
}
''')
print('PASS music sequence reset with loaded or unavailable track')
run('''
#define XA_RING_SLOTS 8
#define XA_PCM_SAMPLES_MAX 4032
#define NDSP_WBUF_QUEUED 1
#define NDSP_WBUF_PLAYING 2
static int g_xa_active=1,g_xa_paused,g_xa_fp=1,g_ndsp_ready=1,g_xa_eof,g_xa_write_idx;
static int g_xa_rate,g_xa_stereo=-1,g_xa_stride=32,g_xa_next_lba,g_xa_cur_lba,g_xa_end_lba=70;
static int g_xa_rbuf_pos,g_xa_file_no=1,g_xa_chan_no,g_xa_had_audio,g_stat_xa_secs;
static int32_t g_xa_prev[2][2];
static uint32_t g_xa_generation;
static int replace_on_lock;
#define LightLock_Unlock(lock) ((void)0)
#define LightLock_Lock(lock) do { if(replace_on_lock) ++g_xa_generation; } while(0)
static int16_t g_xa_pcm_ring[8*4032];
static uint8_t sectors[70][2352];
static struct { int status, frames, lba, span; } g_xa_bufs[8];
static const uint8_t *xa_read_next_sector_seq(void) {
    ++g_xa_rbuf_pos;
    return sectors[g_xa_cur_lba++];
}
static int xa_any_busy_locked(void) {
    for(int i=0;i<8;i++) if(g_xa_bufs[i].status) return 1;
    return 0;
}
static void xa_queue_slot_locked(int i,int16_t *p,int frames,int st,int rt,int pos,int span) {
    assert(frames*(1+st)<=4032 && pos+span<=g_xa_end_lba);
    assert(frames*150==span*rt || (pos+span==g_xa_end_lba && frames*150>span*rt));
    g_xa_stereo=st; g_xa_rate=rt;
    g_xa_bufs[i].status=1;g_xa_bufs[i].frames=frames;g_xa_bufs[i].lba=pos;g_xa_bufs[i].span=span;
}
''' + section(snd,'static inline int16_t clamp16','/* Recycle only') +
    section(snd,'static const int16_t kXaF0','static const uint8_t *xa_read_next_sector_seq') +
    section(snd,'static void xa_fill_ring_locked','static void xa_worker_thread') + '''
int main(void) {
    for (int i=-32768; i<32767; ++i) assert(boost_xa_sample(i)<=boost_xa_sample(i+1));
    for (int i=0;i<70;i++) if (i==3 || i==40) {
        sectors[i][16]=1; sectors[i][18]=4; sectors[i][19]=(i==3)?4:1;
    }
    xa_fill_ring_locked(8);
    assert(g_xa_bufs[0].span==3 && g_xa_bufs[1].lba==3 && g_xa_bufs[1].frames==4032);
    assert(g_xa_bufs[2].lba==35 && g_xa_bufs[2].span==5 && g_xa_cur_lba==40);
    g_xa_prev[0][0]=123;
    xa_fill_ring_locked(8);
    assert(g_xa_prev[0][0]==123 && g_xa_cur_lba==40);
    memset(g_xa_bufs,0,sizeof(g_xa_bufs));
    xa_fill_ring_locked(8);
    assert(g_xa_bufs[3].lba==40 && g_xa_bufs[3].frames==2016 && g_xa_bufs[3].span==8);
    assert(g_xa_next_lba==70 && g_stat_xa_secs==2 && g_xa_eof);
    memset(g_xa_bufs,0,sizeof(g_xa_bufs));
    g_xa_next_lba=g_xa_cur_lba=69;
    g_xa_eof=g_xa_write_idx=0;
    sectors[69][16]=1; sectors[69][18]=4; sectors[69][19]=1;
    xa_fill_ring_locked(8);
    assert(g_xa_next_lba==70 && g_xa_eof && g_xa_bufs[0].span==1);
    assert(g_xa_bufs[0].frames==2016);
    memset(g_xa_bufs,0,sizeof(g_xa_bufs));
    g_xa_next_lba=g_xa_cur_lba=69;
    g_xa_eof=g_xa_write_idx=0;
    replace_on_lock=1;
    g_xa_prev[0][0]=321;
    xa_fill_ring_locked(8);
    assert(!g_xa_bufs[0].status && g_xa_prev[0][0]==321 && !g_xa_eof);
}
''')
print('PASS XA gain, gaps, mono/stereo frames, format retry, EOF')

# Simulate stop/replacement and HOME while the producer is inside fread.
run('''
#define XA_SECTOR_BYTES 2352
#define XA_READ_SECTORS 8
static FILE *g_xa_fp,*g_xa_reading,*replacement;
static int locked=1, action, closed, g_xa_active=1, g_xa_paused, g_xa_eof;
static int g_xa_had_audio, g_xa_write_idx, g_xa_cur_lba, g_xa_end_lba=12;
static int g_xa_rbuf_pos,g_xa_rbuf_count,g_xa_lock_inited=1,g_ndsp_ready;
static uint8_t g_xa_rbuf[XA_SECTOR_BYTES*XA_READ_SECTORS];
static uint32_t g_xa_generation;
static int g_xa_bufs[8],g_xa_slot_lba[8],g_xa_slot_frames[8],g_xa_slot_stride[8];
#define ndspChnWaveBufClear(...) ((void)0)
#define LightLock_Lock(x) do { assert(!locked);locked=1; } while(0)
#define LightLock_Unlock(x) do { assert(locked);locked=0; } while(0)
static int close_file(FILE *fp){assert(!locked);++closed;return fclose(fp);}
#define fclose close_file
''' + section(snd,'void psx_xa_stop(void) {','void psx_xa_set_vol') + '''
static size_t io(void *buf,size_t bytes,size_t count,FILE *fp){
    assert(!locked && fp==g_xa_reading && count<=XA_READ_SECTORS);
    if(action==1){
        psx_xa_stop();
        assert(!closed && !g_xa_fp);
        g_xa_fp=replacement;
    }else if(action==2)g_xa_paused=1;
    memset(buf,42,bytes*count);
    return count;
}
#define fread io
''' + section(snd,'static const uint8_t *xa_read_next_sector_seq','static void xa_apply_mix_locked') + '''
int main(void){
    g_xa_fp=tmpfile();replacement=tmpfile();assert(g_xa_fp && replacement);
    action=1;
    assert(!xa_read_next_sector_seq() && locked && closed==1 && g_xa_generation==1);
    assert(!g_xa_cur_lba && !g_xa_rbuf_count && g_xa_fp==replacement);
    action=2;
    assert(!xa_read_next_sector_seq() && locked && !g_xa_cur_lba);
    g_xa_paused=0;
    assert(*xa_read_next_sector_seq()==42 && g_xa_cur_lba==1 && !g_xa_paused);
    locked=0;
    psx_xa_stop();assert(closed==2 && !g_xa_fp);
}
''')
print('PASS XA unlocked read, replacement ownership and pause/resume')

if args.save:
    run('''
struct DIRENTRY { char name[20]; long size; };
#define O_CREAT 512
#define O_WRONLY 2
static const char *kSaveDir=".";
static void ensure_save_dir(void){}
static int fail_sync;
static int sync_test(int fd){ if (!fail_sync) return fsync(fd); errno=ENOSPC; return -1; }
#define fsync sync_test
''' + section('psx_threads.c','static DIR *g_mc_dir','long psx_mc_format') + '''
int main(int argc,char **argv) {
    char data[7936], copy[7936], name[]="BASLUS-00603-DASH00";
    FILE *f=fopen(argv[1],"rb");assert(f && fread(data,1,sizeof(data),f)==sizeof(data));fclose(f);
    int fd=psx_mc_open(name,O_CREAT);assert(fd>=10 && !psx_mc_close(fd));
    assert(access(name,F_OK));
    for(int i=0;i<2;i++) {
        fd=psx_mc_open(name,O_WRONLY);assert(fd>=10);
        assert(psx_mc_write(fd,data,sizeof(data))==sizeof(data) && !psx_mc_close(fd));
    }
    assert(mc_verify_save_integrity(name)&&mc_verify_save_integrity("BASLUS-00603-DASH00.bak"));
    for(int i=0;i<4;i++) {
        memcpy(copy,data,sizeof(data));
        int len=i==0?128:(i==1?7935:7936);
        if(i==2) copy[1234]^=1;
        fail_sync=i==3;
        fd=psx_mc_open(name,O_WRONLY);
        assert(psx_mc_write(fd,copy,len)==len && psx_mc_close(fd)==-1);
        assert(mc_verify_save_integrity(name));
    }
    assert(!remove(name));
    struct DIRENTRY de;
    assert(firstfile("bu00:*",&de)&&!strcmp(de.name,name)&&!nextfile(&de));
    fd=psx_mc_open(name,0);
    assert(psx_mc_read(fd,copy,sizeof(copy))==sizeof(copy)&&!memcmp(copy,data,sizeof(copy)));
    assert(!psx_mc_close(fd));
    assert(!truncate("BASLUS-00603-DASH00.bak",128));
    assert(psx_mc_open(name,0)==-1 && !firstfile("bu00:*",&de));
}
''', args.save.resolve())
    print('PASS save round-trip, truncation, corruption, ENOSPC, backup-only enumeration and read')

if args.build and args.sd:
    s = (args.build / 'psx_reloc_table.c').read_text()
    exe = (args.sd / 'ROCK_NEO.EXE').read_bytes()
    overlays = re.findall(r'g_ovl_(\w+)_funcs\[\] = \{(.*?)\};', s, re.S)
    assert len(overlays) == 44
    for name, body in overlays:
        table = [int(x,16) for x in re.findall('0x([A-F0-9]+)u',body)]
        assert table == sorted(table) and table, name
        if name.startswith('r3_st'):
            stage = int(name[-2:],16)
            for addr in (0x88fa8, 0x89714, 0x89790):
                assert struct.unpack_from('<I',exe,addr+stage*4-0x10000+2048)[0] in table, name
        elif name == 'r3_sup':
            assert {0x801d8130,0x801d816c} <= set(table)
        else:
            assert 0x800d8804 in table
    print('PASS 44 static overlay maps and dispatch entrypoints')
    banks = 0
    for file in (args.sd/'CDDATA/DAT').glob('*.BIN'):
        b = file.read_bytes()
        for offset in range(0,len(b)-2048,2048):
            if b[offset+2048:offset+2052] != b'pBAV': continue
            kind, size, count, slot, _, addr, h = struct.unpack_from('<7I',b,offset)
            if kind != 5: continue
            banks += 1
            assert h == 0xA20 + 512*struct.unpack_from('<H',b,offset+2066)[0] <= 0x1A20
            assert size == struct.unpack_from('<I',b,offset+2060)[0]
            assert slot < 5 and 0 < size-h <= 524288-addr
            assert count == 1+(h+2047)//2048+(size-h+2047)//2048
    assert banks
    print('PASS',banks,'bank headers and sector extents')

run('''
#define PCM_POOL_BYTES 512
#define PCM_CACHE_SLOTS 4
#define NDSP_WBUF_PLAYING 2
#define NDSP_WBUF_QUEUED 1
typedef struct {int status; uint8_t *data_pcm16; unsigned nsamples;} ndspWaveBuf;
static struct {ndspWaveBuf bufs[2];} g_voices[23];
static struct {int valid;} g_pcm_cache[4];
static uint8_t g_pcm_pool[512];
static unsigned g_pcm_pool_used;
''' + section(snd,'static int pcm_reserve','static PcmCacheEntry *decode') + '''
int main(void) {
    g_voices[0].bufs[1]=(ndspWaveBuf){2,g_pcm_pool+64,96};
    g_voices[22].bufs[0]=(ndspWaveBuf){1,g_pcm_pool,32};
    g_pcm_pool_used=512;
    assert(pcm_reserve(256)==0 && g_pcm_pool_used==256);
    assert(pcm_reserve(320)==-1 && g_voices[0].bufs[1].status==2);
    g_voices[0].bufs[1].status=0;
    assert(pcm_reserve(320)==0 && g_pcm_pool_used==64);
}
''')
print('PASS PCM wrap with playing and queued ranges')

run('''
typedef struct { int nRows,nLines,alterCharIndex; } TGLP_s;
typedef struct {float left,right,top,bottom;} bounds;
typedef struct {int sheetIndex;float xAdvance;bounds vtxcoord,texcoord;} fontGlyphPos_s;
static TGLP_s info_stub={5,1,999};
static TGLP_s *fontGetGlyphInfo(void *p){return &info_stub;}
static TGLP_s *fontGetInfo(void *p){return &info_stub;}
static int fontGlyphIndexFromCodePoint(void *p,unsigned cp){return cp-32;}
static int decode_utf8(unsigned *cp,const uint8_t *p){*cp=*p;return 1;}
static void fontCalcGlyphPos(fontGlyphPos_s *g,void *f,int id,int flags,float x,float y){
    *g=(fontGlyphPos_s){id/5,9,{0,8,0,10},{0,1,0,1}};
}
#define GLYPH_POS_CALC_VTXCOORD 1
static int g_sysfont_ready=1,g_sysfont_num_sheets=18;
static struct {int data;} g_sysfont_sheets[18];
static int mode[8],count;
#define bot_emit_quad_raw(x,y,z,w,u,v,a,b,c,d,e,f,h,i,j,k,sheet) (mode[count++]=(sheet))
''' + section('psx_botui.c','static float layout_text','static void draw_text(') + '''
int main(void) {
    g_sysfont_sheets[17].data=1;
    assert(measure_text(1,"yqz")==33 && count==0);
    draw_text_raw(0,0,1,"yqz",0,0,0,0);
    assert(count==3 && mode[0]==17 && mode[1]==-2 && mode[2]==-2);
}
''')
print('PASS sheet 17, missing sheet, invalid glyph, matching measured advances')

if args.save:
    import sys
    sys.path.insert(0,str(ROOT/'tools'))
    sys.dont_write_bytecode = True
    from save_transfer import extract, mcs
    payload = args.save.read_bytes()[:7936]
    encoded = mcs(payload, 0)
    assert len(encoded) == 8320 and extract(encoded, 0) == payload
    for i in (90, 600, 8020):
        bad = bytearray(encoded)
        bad[i] ^= 1
        try:
            extract(bad, 0)
        except ValueError:
            continue
        raise AssertionError(f'accepted a corrupt MCS at offset {i}')
    print('PASS MCS round trip, directory and payload damage')

# Use real settings I/O in an isolated directory, including legacy partial files.
run('''
static void APT_CheckNew3DS(bool *model) { *model=false; }
''' + section('psx_botui.c','int g_3ds_widescreen','/* Ring buffer for optional').replace('sdmc:/3ds/RockMan3DS/','') + r'''
int main(void) {
    FILE *f=fopen(kSettingsPath,"w");
    fputs("fps60=1\nui_theme=2\n",f); fclose(f);
    psx_settings_load();
    assert(g_3ds_ui_theme==2 && !g_3ds_60fps && bottom_motion && bottom_gauges);
    bottom_gauges=bottom_motion=0;
    psx_settings_save();
    bottom_gauges=bottom_motion=1;
    psx_settings_load();
    assert(!bottom_gauges && !bottom_motion);
    psx_settings_save(); /* rotate the new schema into the backup */
    assert(read_settings(kSettingsPath,false,true));
    f=fopen(kSettingsPath,"w");
    fputs("widescreen=0\nbtn_preset=",f); fclose(f);
    g_3ds_ui_theme=0;bottom_gauges=bottom_motion=1;
    psx_settings_load();
    assert(g_3ds_widescreen && g_3ds_ui_theme==2);
    assert(!bottom_gauges && !bottom_motion);
    g_3ds_ui_theme=3;
    psx_settings_save();
    assert(read_settings(kSettingsPath,false,true));
    assert(read_settings(kSettingsBackup,true,false) && g_3ds_ui_theme==2);
}
''')
print('PASS settings migration, invalid primary, backup retention and verified replacement')

cd = 'psx_cd.c'
run(section(cd,'#define MAX_DISC_FILES','/* PsyQ libcd') +
    section(cd,'static uint8_t g_sec_buf','static inline u_char to_bcd') +
    section(cd,'void psx_cd_init_index','int CdInit(') +
    section(cd,'int CdGetSector','void psx_cd_set_paused') + r'''
static void make_data(const char *name, int len) {
    FILE *f=fopen(name,"wb"); assert(f);
    while(len--) fputc(42,f);
    assert(!fclose(f));
}
int main(void) {
    FILE *f=fopen("disc_lba.txt","w");
    fputs("40\t2048\tb\n10\t2050\ta\n11\t2048\toverlap\n",f); fclose(f);
    psx_cd_init_index(".");
    assert(g_file_count==2 && g_files[0].lba_start==10);
    uint8_t buf[2048];
    assert(!read_lba_user_data(10,buf));
    make_data("a",2049);
    assert(!read_lba_user_data(11,buf));
    make_data("a",2050);
    assert(read_lba_user_data(11,buf) && buf[1]==42 && buf[2]==0);
    assert(!CdGetSector(buf,1));
    g_sec_offset=0;
    assert(CdGetSector(buf,3) && !CdGetSector(buf,513) && CdGetSector(buf,512));
    assert(!CdGetSector(buf,1));
    mkdir("mods",0700);
    make_data("mods/a",31*2048);
    psx_cd_init_index(".");
    assert(!read_lba_user_data(10,buf));
    make_data("mods/a",3*2048);
    assert(read_lba_user_data(10,buf) && read_lba_user_data(12,buf));
    assert(psx_language_pack()==0);
    mkdir("language",0700);
    f=fopen("language/disc_lba.txt","w");assert(f);
    fputs("10\t2048\tlanguage/translated\n",f);
    for(int i=1;i<247;i++)fprintf(f,"%d\t2048\tunused%d\n",10+i,i);
    fclose(f);
    make_data("language/translated",2047);
    psx_cd_init_index(".");
    assert(psx_language_pack()<0);
    make_data("language/translated",2048);
    psx_cd_init_index(".");
    assert(psx_language_pack()==1 && read_lba_user_data(10,buf));
    assert(!rename("language","disabled"));
    psx_cd_init_index(".");
    assert(psx_language_pack()==0 && read_lba_user_data(10,buf) && read_lba_user_data(12,buf));
}
''')
print('PASS disc index ordering, overlap, retry, truncation, partial sectors and mods')

# Compare all texels of wrapped, windowed and direct-color pages. The
# packed format must retain the PS1 color and binary coverage exactly.
run('''
typedef struct { int compact; unsigned window; struct { void *data; } tex; } TexCacheEntry;
static uint16_t g_vram[512][1024], small[65536];
static uint32_t wide[65536], g_tex_uploads;
static void *flush_start;
static unsigned flush_size;
#define GSPGPU_FlushDataCache(p,n) (flush_start=(p), flush_size=(n))
''' + section(gpu,'static uint8_t g_morton8','bool psx_gpu_init_3ds') +
    section(gpu,'static inline int window_coord','static volatile VSYNC_FUNC') +
    section(gpu,'static inline uint32_t psx555_to_ctr_abgr','static uint32_t compute_page_gen') +
    section(gpu,'/* Opaque PS1 primitives','static inline void refresh_tex_if_dirty') + '''
int main(void){
    init_morton_table();
    for(unsigned i=0;i<65536;i++){
        unsigned c=opaque_texel(i);
        assert((c>>11)==(i&31) && ((c>>6)&31)==((i>>5)&31) &&
               ((c>>1)&31)==((i>>10)&31) && (c&1)==(i!=0));
    }
    for(int y=0;y<512;y++)for(int x=0;x<1024;x++)
        g_vram[y][x]=(x*7919+y*29)&65535;
    for(int tp=0;tp<3;tp++)for(int w=0;w<2;w++){
        TexCacheEntry a={0,w?0x6c33f:0,{wide}},b={1,a.window,{small}};
        int page=(tp<<7)|31;
        decode_vram_page_to_c3d(&a,page,0x7fff,~0u);
        decode_vram_page_to_c3d(&b,page,0x7fff,~0u);
        assert(flush_start==small && flush_size==sizeof(small));
        for(int i=0;i<65536;i++){
            unsigned c=wide[i];
            assert(small[i]==(((c>>16)&0xf800)|((c>>13)&0x7c0)|((c>>10)&62)|!!(c&255)));
        }
        decode_vram_page_to_c3d(&b,page,0x7fff,1u<<31);
        assert(flush_start==small+31*2048 && flush_size==4096);
    }
}
''')
print('PASS RGB555, transparent black, windowed and wrapped texture pages and partial flush')

# Mock only the hardware APIs. Exercise production slot selection and signed hash hints.
run(section(gpu,'#define TEX_NORMAL_SLOTS','#define TEX_CACHE_SLOTS').splitlines()[0] + '\n' +
    next(l for l in (ROOT/'src'/gpu).read_text().splitlines() if l.startswith('#define TEX_CACHE_SLOTS')) +
    '''
typedef int C3D_Tex;
''' + section(gpu,'typedef struct {\n    uint32_t key;', '/* 1 MB PS1 shadow') + '''
static TexCacheEntry g_tex_cache[TEX_CACHE_SLOTS];
static int8_t g_tex_hash[256];
static int g_tex_slot_cap=TEX_NORMAL_SLOTS;
static bool g_tex_alloc_blocked;
static unsigned g_window, g_pass=1, available=8000000;
#define linearSpaceFree() available
#define compute_page_gen(x) 0
#define compute_clut_gen(x,y) 0
#define refresh_tex_if_dirty(...) ((void)0)
#define decode_vram_page_to_c3d(...) ((void)0)
#define C3D_TexInit(...) 1
#define C3D_TexSetFilter(...) ((void)0)
#define C3D_TexSetWrap(...) ((void)0)
#define GPU_TEXTURE_FILTER_PARAM int
#define g_3ds_smooth_tex 0
#define GPU_LINEAR 0
#define GPU_NEAREST 1
''' + section(gpu,'static bool tex_reusable','/* --- Hardware Top-Screen BMP') + '''
int main(void) {
    memset(g_tex_hash,-1,sizeof(g_tex_hash));
    for(int i=0;i<32;i++) assert(resolve_tex_slot(0,i,false)==i);
    available=4000000;
    assert(resolve_tex_slot(0,32,false)==-1);
    ++g_pass;g_tex_alloc_blocked=false;
    assert(resolve_tex_slot(0,32,false)==0);
    available=8000000;
    ++g_pass;g_tex_alloc_blocked=false;
    for(int i=1;i<=64;i++) assert(resolve_tex_slot(0,i,false)>=0);
    g_pass+=3;
    assert(resolve_tex_slot(0,65,false)<64 && !g_tex_cache[64].inited);
    ++g_pass;
    for(int i=1;i<=128;i++) assert(resolve_tex_slot(0,i,false)>=0);
    assert(g_tex_slot_cap==128 && resolve_tex_slot(0,129,false)==-1);
    for(int i=1;i<=128;i++) {
        int s=resolve_tex_slot(0,i,false);
        assert(s>=0 && g_tex_cache[s].key==i);
    }
    ++g_pass;
    assert(resolve_tex_slot(0,129,false)>=0);
    ++g_pass;
    int wide=resolve_tex_slot(0,127,true);
    assert(wide>=0 && !g_tex_cache[wide].compact);
}
''')
print('PASS texture pressure recovery, 128 pinned slots and safe exhaustion')

# Exercise the same gesture recognizer used by the 3DS poll loop.
run('''
struct { int routine_0,routine_1,stage_no,sce_no,area_no; } Game_work={3,2};
uint8_t Sce_flag[256];
''' + (ROOT/'src/ui_finds.h').read_text().replace('#pragma once','') + '''
FindIndex finds;
FindCount progress;
struct { int unk00; } Scene_work;
struct { int tbl_sel,unk44E; } Player_work[1];
struct { int active_0; } D_80098910;
enum { PAD_LEFT=1,PAD_UP,PAD_RIGHT,PAD_TRIANGLE,PAD_DOWN,PAD_CROSS,PAD_L1,
       PAD_START,PAD_R1,PAD_R2=16,PAD_L2=32 };
int Moji_flag,D_80098004,g_3ds_ui_theme,g_3ds_is_n3ds,g_3ds_widescreen,
    g_3ds_modern_move,g_3ds_eight_way,g_3ds_btn_preset,g_3ds_shoulder_mode,
    g_3ds_cstick_inv_x,g_3ds_gyro_aim,g_3ds_fast_text,g_3ds_smooth_tex,
    g_3ds_60fps,g_3ds_show_fps,notify_updates,bottom_motion=1,bottom_gauges=1,g_3ds_touch_cam_dx,g_3ds_touch_cam_dy,
    g_3ds_lockon_toggle,g_3ds_lockon_latched,export_result,
    g_3ds_swap_arm_req,g_3ds_data_save_req,g_ui_center;
enum {UPDATE_EXISTS=5};
int checking,confirm_download,update_result,available,downloads,checks;
int update_available(void){return available && !checking;}
void start_update(int download){
    if(download){assert(confirm_download);downloads++;confirm_download=0;}
    else checks++;
}
void check_updates(void){}
void psx_settings_save(void){}
int export_report(bool full){return 1;}
int psx_can_save_now(void){return 1;}
''' + (ROOT/'src/ui_touch.h').read_text().split('#include "code_8005C258.h"')[1] + '''
#define poll psx_botui_handle_touch
int tap(int x,int y){
    poll(1,1,0,x,y);
    return poll(0,0,1,0,0);
}
int main(void){
    finds.room_count=5;finds.rooms[64]=1u<<2;
    progress=count_finds(&finds,0,0,Sce_flag);
    Game_work.routine_0=0;
    tap(25,160);assert(tab==STATUS);
    tap(25,211);assert(tab==OPTIONS && psx_ui_modal());
    tap(25,25);assert(tab==STATUS);
    Game_work.routine_0=3;
    tap(25,160);assert(tab==FINDS && !find_open && !psx_ui_modal());
    tap(150,80);assert(find_open && find_room==2 && find_page==0);
    tap(260,21);assert(!find_open);
    tap(150,106);assert(!find_open);
    tap(265,18);assert(world_view);
    tap(110,211);assert(!find_open);
    tap(245,217);assert(world_view==2);
    tap(245,217);assert(world_view==1);
    tap(265,18);assert(!world_view);
    tap(110,211);assert(find_open && find_room==0);
    tap(180,207);assert(find_room==2);
    tap(270,55);assert(find_room==0);
    tap(260,21);assert(!find_open);
    tap(252,211);assert(find_room==2 && find_open);
    tap(275,90);assert(find_open && tab==FINDS);
    Sce_flag[0x440/8]=0x80;
    FindIndex mixed=finds;
    mixed.rooms[64]|=1;
    mixed.rooms[65]=mixed.rooms[66]=mixed.rooms[67]=mixed.rooms[68]=1;
    mixed.value[64]=0x1f;mixed.value[65]=0x58;mixed.value[66]=0x20;
    mixed.value[67]=0x45;mixed.money[68]=1;
    FindCount counts=count_finds(&mixed,0,0,Sce_flag);
    assert(counts.total==5 && counts.found==1);
    for(int i=0;i<FIND_TYPES;i++){
        assert(counts.available[i]==1 && counts.collected[i]==(i==FIND_PART));
    }
    int target_page=-1;
    assert(category_target(&mixed,0,0,FIND_PART,Sce_flag,&target_page)==-1);
    assert(category_target(&mixed,0,0,FIND_ZENNY,Sce_flag,&target_page)==0 && target_page==1);
    mixed.room_count=0;
    assert(category_target(&mixed,0,0,FIND_ZENNY,Sce_flag,&target_page)==-1);
    Sce_flag[0x440/8]=0;
    tap(25,211);tap(177,19);assert(tab==REPORT && psx_ui_modal());
    tap(262,18);assert(tab==OPTIONS);tap(260,19);assert(tab==STATUS);
    poll(1,1,0,143,150);
    poll(1,0,0,250,215);
    assert(!poll(0,0,1,0,0) && g_3ds_touch_cam_dx==107 && !g_ui_center);
    Player_work[0].tbl_sel=2;Player_work[0].unk44E=1;
    poll(1,1,0,155,45);
    poll(1,0,0,180,127);
    assert(!poll(0,0,1,0,0) && !g_3ds_swap_arm_req);
    tap(279,44);assert(!g_3ds_swap_arm_req);
    tap(255,44);
    assert(g_3ds_swap_arm_req);
    g_3ds_swap_arm_req=0;
    poll(1,1,0,108,215);
    poll(1,0,0,155,215);
    assert(!poll(0,0,1,0,0) && !g_3ds_data_save_req);
    Scene_work.unk00=1;
    poll(1,1,0,230,205);
    Scene_work.unk00=0;
    assert(!poll(0,0,1,0,0) && !g_ui_center);
    assert(!tap(125,150) && tap(125,150)==PAD_L2);
    assert(!tap(238,216) && g_ui_center);
    g_ui_center=0;
    poll(1,1,0,120,145);
    for(int i=0;i<10;i++)assert(!poll(1,0,0,120,145));
    assert(poll(1,0,0,120,145)==PAD_R2);
    assert(!poll(0,0,1,0,0));
    tap(25,120);
    assert(tab==EQUIP && tap(125,118)==PAD_START);
    assert(psx_touch_submenu()==2 && !psx_touch_submenu());
    tap(25,211);
    assert(psx_ui_modal());
    tap(75,55);
    assert(g_3ds_widescreen);
    tap(295,55);
    assert(!g_3ds_widescreen);
    tap(130,165);
    tap(130,132);
    assert(g_3ds_show_fps && !g_3ds_60fps);
    tap(120,175);assert(page==BOTTOM);
    tap(90,95);tap(260,135);
    assert(!bottom_motion && !bottom_gauges);
    tap(250,18);assert(page==VIDEO);
    g_3ds_is_n3ds=1;
    tap(170,214);assert(page==BOTTOM);
    tap(260,95);tap(98,135);
    assert(bottom_gauges && bottom_motion && !g_3ds_60fps);
    tap(120,55);assert(g_3ds_ui_theme==1);
    tab=OPTIONS;page=HOME;
    tap(170,214);assert(page==UPDATES);
    tap(250,210);assert(checks==1 && !downloads);
    tap(165,162);assert(!confirm_download);
    available=1;tap(165,162);assert(confirm_download && !downloads);
    tap(130,210);assert(!confirm_download && !downloads);
    tap(165,162);tap(265,20);assert(!confirm_download && page==UPDATES);
    tap(165,162);tap(255,210);assert(downloads==1 && !confirm_download);
    checking=1;tap(165,162);tap(255,210);assert(downloads==1 && checks==1);
    // A ring read completes between touch-down and the next draw.
    tab=FINDS;page=HOME;Game_work.area_no=2;
    progress=count_finds(&finds,0,2,Sce_flag);
    assert(progress.left==1);
    poll(1,1,0,252,211);
    Game_work.area_no=1;
    poll(0,0,1,0,0);
    assert(!find_open);
    Game_work.area_no=2;
    poll(1,1,0,252,211);
    index_finds(&finds,3,NULL,0);
    poll(0,0,1,0,0);
    assert(!find_open);
    poll(0,1,1,252,211);
    assert(!find_open);
}
''')
print('PASS touch gestures, scene transitions, inventory routing and Old 3DS options')

run('''
typedef unsigned long u_long;
typedef struct { int y; } DRAWENV;
typedef struct { int y; } DISPENV;
static DRAWENV g_draw_env;
static DISPENV g_disp_env;
static int expected;
static void DrawOTag(u_long *ot){
    assert(g_draw_env.y==expected && g_disp_env.y==256-expected);
    assert((int)*ot-g_draw_env.y+1==240);
}
''' + (ROOT/'src/psx_gpu.c').read_text().split('/* The game switches PS1 draw pages')[1].split('*/',1)[1] + '''
int main(void){
    for(int i=0;i<2;i++){
        expected=i*256;
        g_draw_env.y=256-expected; g_disp_env.y=expected;
        DRAWENV draw={expected};
        DISPENV disp={256-expected};
        u_long bottom=expected+239;
        psx_draw_midframe(&bottom,&draw,&disp);
        assert(g_draw_env.y==256-expected && g_disp_env.y==expected);
    }
}
''')
print('PASS interpolated HUD uses the current PS1 page and restores the display state')

run((ROOT/'src/ui_finds.h').read_text().replace('#pragma once','')+'''
int main(void){
    uint8_t flags[256]={0};
    FindIndex idx={.room_count=3};
    char text[48];
    uint8_t label[]={0x15,0x30,0xa0,4,0,0x2a,0x45,0x91};
    assert(find_text(text,label,sizeof(label))==5 && !strcmp(text,"Aa Uu"));
    idx.rooms[64]=(1u<<1)|(1u<<2);
    idx.rooms[65]=1u<<2;idx.money[65]=1;
    FindCount c=count_finds(&idx,0,1,flags);
    assert(c.total==2 && c.found==0 && c.left==1);
    flags[0x440/8]=0x80;
    c=count_finds(&idx,0,2,flags);
    assert(c.total==2 && c.found==1 && c.left==1 && c.items==1 && c.item_total==1 && c.room_total==2);
    assert(!count_finds(&idx,0,1,flags).left);
    assert(!count_finds(&idx,1,1,flags).total);
    flags[0x440/8]=0;
    assert(count_finds(&idx,0,2,flags).left==2);
    index_finds(&idx,0,flags,sizeof(flags));
    assert(idx.stage==-1);
}
''')
print('PASS duplicate spawns, room changes, save flag rollback and short overlays')
run((ROOT/'src/ui_finds.h').read_text().replace('#pragma once','')+'''
static uint8_t bits[256];
static ProgressState state;
static void put(int n){bits[n/8]|=128u>>(n%8);}
static Checklist count(void){return global_count(bits,&state);}
int main(int argc,char **argv){
    int limit=0;
    for(int i=0;i<CHECK_GROUPS;i++)limit+=check_limits[i];
    assert(limit==GLOBAL_TOTAL && count().total==0);
    for(int limit=GLOBAL_TOTAL;limit<=GLOBAL_TOTAL+1;limit++){
        for(int n=0;n<=limit;n++){
            Checklist c={.total=n,.limit=limit};
            assert((completion_tenths(c)==1000)==(n==limit));
            if(n>0)assert(completion_tenths(c)>0);
        }
    }
    for(int i=0;i<2048;i++){
        put(i);
        Checklist c=count();
        for(int k=0;k<CHECK_GROUPS;k++)assert(c.done[k]<=check_limits[k]);
        if(i>=0x600 || (i>=0x318 && i<0x320))assert(!c.total);
        memset(bits,0,sizeof bits);
    }
    /* Actual normal new-game flags, stock, optional starting bonus. */
    put(0x527);put(0x4c0);
    for(int i=0x580;i<=0x58f;i++)put(i);
    put(0x5a3);put(0x5a4);put(0x5c0);
    assert(!count().total);
    put(0x590);assert(!count().total && count().limit==GLOBAL_TOTAL+1);
    put(0x510);assert(count().total==1 && count().limit==GLOBAL_TOTAL+1);
    put(0x206);put(0x207);assert(!count().done[QUESTS_WORLD]);
    put(0x205);assert(count().done[QUESTS_WORLD]==1);
    put(0x54b);assert(!count().done[DONATIONS_WORLD]);
    put(0x38);assert(count().done[DONATIONS_WORLD]==1);
    put(0x21e);assert(count().done[QUESTS_WORLD]==2);
    put(0x569);assert(count().done[QUESTS_WORLD]==2);
    memset(bits,0,sizeof bits);
    int input=0x559;
    for(unsigned r=0;r<sizeof(recipes)/sizeof(*recipes);r++){
        memset(bits,0,sizeof bits);
        for(int j=0;j<recipes[r].size;j++)put(input++);
        assert(count().done[MATERIALS_WORLD]==recipes[r].size);
        memset(bits,0,sizeof bits);
        put(0x2f4+r);assert(count().done[MATERIALS_WORLD]==recipes[r].size);
        memset(bits,0,sizeof bits);
        put(recipes[r].result);assert(count().done[MATERIALS_WORLD]==recipes[r].size);
    }
    assert(input==0x57d);
    /* Late-game fixture with only the necessary bits. No inventory
     * materials, pending trades, shop bits or temporary flags. */
    memset(bits,0,sizeof bits);
    for(unsigned i=0;i<sizeof(global_rewards);i++)put(0x400+global_rewards[i]);
    for(int i=0x320;i<=0x33f;i++)put(i);
    for(int i=0x500;i<=0x53d;i++)if(i!=0x510 && i!=0x527)put(i);
    for(int i=0x4c2;i<=0x4cd;i++)put(i);
    for(int i=0x38;i<=0x3f;i++)put(i);
    for(int i=0x50;i<=0x5c;i++)put(i);
    int milestones[]={0x34a,0x201,0x202,0x203,0x314,0x315,0x205,0x207,0x211,0x213,
                      0x214,0x21b,0x234,0x37,0x2f,0x1e0,0x1e1,0x1e2};
    for(unsigned i=0;i<sizeof(milestones)/sizeof(int);i++)put(milestones[i]);
    state.life_max=160;state.capacity=99;state.restored=1;
    memcpy(state.levels,max_levels,sizeof(max_levels));
    for(int i=0;i<2048;i++)if(checked_flag(bits,i)){
        bits[i/8]^=128u>>(i%8);
        assert(completion_tenths(count())<1000);
        put(i);
    }
    for(int w=0;w<12;w++)for(int j=0;j<5;j++)if(state.levels[w][j]){
        state.levels[w][j]--;assert(count().total==GLOBAL_TOTAL-1);
        state.levels[w][j]++;
    }
    state.restored=0;assert(count().total==GLOBAL_TOTAL-1);state.restored=1;
    state.capacity=98;assert(count().total==GLOBAL_TOTAL-1);state.capacity=99;
    state.life_max=144;assert(count().total==GLOBAL_TOTAL-1);state.life_max=160;
    Checklist all=count();
    for(int k=0;k<CHECK_GROUPS;k++)assert(all.done[k]==check_limits[k]);
    assert(all.total==GLOBAL_TOTAL && completion_tenths(all)==1000);
    put(0x590);assert(completion_tenths(count())<1000);
    put(0x510);assert(completion_tenths(count())==1000);
    bits[0x590/8]&=127;
    bits[0x510/8]&=127;
    state.levels[0][0]--;
    assert(count().total==GLOBAL_TOTAL-1);
    state.levels[0][0]++;
    bits[0x55/8]&=~(128u>>(0x55%8));
    assert(count().total==GLOBAL_TOTAL-1);
    memset(bits,0,sizeof bits);
    memset(&state,0,sizeof state);
    assert(!count().total);
}
''')
print("PASS all 2048 isolated scene bits, crafting, quest outcomes, donations, upgrades, 100% threshold and rollback")
if args.sd:
    run((ROOT/'src/ui_finds.h').read_text().replace('#pragma once','')+'''
    int main(int argc,char **argv){
        static uint8_t data[0x100000],flags[256],seen[128];

        for(unsigned i=0;i<sizeof(find_layouts)/sizeof(*find_layouts);i++){
            int stage=find_layouts[i].stage;
            char path[2048];
            snprintf(path,sizeof(path),"%s/ST%02X.BIN",argv[1],stage);
            FILE *f=fopen(path,"rb");assert(f);
            uint32_t h[512];
            assert(fread(h,1,sizeof h,f)==sizeof h && h[1]<=sizeof(data));
            assert(fread(data,1,h[1],f)==h[1]);fclose(f);
            FindIndex idx;
            index_finds(&idx,stage,data,h[1]);
            FindCount c=count_finds(&idx,stage,2,flags);
            assert(idx.stage==stage && c.total>0);
            for(int k=0;k<128;k++)if(idx.rooms[k])seen[k]=1;
            if(stage==0){
                assert(c.total==2 && c.left==2 && c.item_total==1);
                assert(idx.value[64]==13 && !idx.money[64]);
                assert(idx.value[65]==560 && idx.money[65]);
            }
            if(stage==4)assert(c.total==4);
            if(stage==5)assert(c.total==5);
            memset(data+find_layouts[i].spawns,255,4);
            index_finds(&idx,stage,data,h[1]);assert(idx.stage==-1);
        }
        for(unsigned i=0;i<sizeof(global_rewards);i++){
            assert(seen[global_rewards[i]]);
            seen[global_rewards[i]]=0;
        }
        for(int i=0;i<128;i++)assert(!seen[i]);
        ProgressState state={0};
        assert(global_count(flags,&state).total==0);
        char path[2048];
        snprintf(path,sizeof(path),"%s/SUPPORT.BIN",argv[1]);
        FILE *support=fopen(path,"rb");assert(support);
        assert(fseek(support,0x4690,SEEK_SET)==0);
        int next=0x59;
        for(unsigned i=0;i<sizeof(recipes)/sizeof(*recipes);i++){
            uint8_t row[8];assert(fread(row,1,8,support)==8);
            for(int j=0;j<3;j++)assert(row[j]==(j<recipes[i].size?next++:255));
            assert(row[4]==i && row[5]==0 && row[6]==0 && row[7]==0);
            assert(recipes[i].result==(row[3]>=128?0x4c0+row[3]-128:0x500+row[3]));
        }
        assert(fgetc(support)==255 && next==0x7d);
        fclose(support);
        snprintf(path,sizeof(path),"%s/../../ROCK_NEO.EXE",argv[1]);
        FILE *exe=fopen(path,"rb");assert(exe);
        assert(fseek(exe,0x8d8ec-0xf800+40,SEEK_SET)==0);
        for(int w=0;w<12;w++)for(int j=0;j<5;j++){
            uint16_t costs[4];assert(fread(costs,2,4,exe)==4);
            for(int i=0;i<4;i++)assert(!!costs[i]==(i<max_levels[w][j]));
        }
        fclose(exe);
    }
    ''',(args.sd/'CDDATA/DAT').resolve())
    print('PASS original stage reward tables and invalid room pointers')
    # Inspect only game message blocks. A random opcode in a texture is not evidence.
    expected={0x320:('ST0E',4),0x324:('ST14',5),0x329:('ST13_00',6),
              0x32f:('ST1A_00',4),0x333:('ST09_00',13),0x34a:('ST03_05',1)}
    for first,(stage,n) in expected.items():
        raw=(args.sd/'CDDATA/DAT'/(stage+'.BIN')).read_bytes()
        blocks=[raw[i+2048:i+2048+size] for i in range(0,len(raw),2048)
                for kind,size,_,addr in [struct.unpack_from('<4I',raw,i)]
                if kind==0 and addr==0x80153000 and i+2048+size<=len(raw)]
        assert len(blocks)==1
        for flag in range(first,first+n):
            field=struct.pack('<H',flag)
            assert re.search(b'\x9c'+re.escape(field)+b'.\xff\x9a'+re.escape(field),blocks[0],re.S)
            assert b'\x9b'+field not in blocks[0]
    print('PASS US script guards for 33 one-time finds, all 22 recipes and 60 upgrade price rows')

run('''
static ssize_t decode_utf8(uint32_t *cp,const uint8_t *p){ *cp=*p;return 1; }
''' + (ROOT/'src/ui_language.h').read_text().replace('#pragma once','') + r'''
int main(void){
    ui_read_language("missing");
    assert(!strcmp(ui_tr("Options"),"Options"));
    FILE *fp=fopen("ui.tsv","wb");assert(fp);
    fputs("Status\tEstado\r\nRoom %02d\tSala %02d\nOther %d\tOtra %s\n",fp);
    fclose(fp);
    ui_read_language("ui.tsv");
    assert(ui_count==2 && !strcmp(ui_tr("Status"),"Estado"));
    assert(!strcmp(ui_tr("Room %02d"),"Sala %02d"));
    assert(!strcmp(ui_tr("Other %d"),"Other %d"));
    assert(!ui_formats_match("%d", "%n"));
    ui_read_language("missing");
    assert(!ui_count);
}
''')
print('PASS language selection, label fallback and format signatures')

run('static uint8_t g_psx_ram[0x200000];\n' +
    section('ui_draw.h','static const uint8_t *map_range','static void map_view') + '''
int main(void){
    uintptr_t p=(uintptr_t)g_psx_ram+0xbc9b8;
    assert(map_range(0x800bc9b8,p,2560,2560)==(void*)p);
    assert(map_range(p+2559,p,2560,1)==(void*)(p+2559));
    assert(!map_range(0,p,2560,1));
    assert(!map_range(p-1,p,2560,1));
    assert(!map_range(p+2559,p,2560,2));
    assert(!map_range(p,p,2560,2561));
    assert(!map_range(UINTPTR_MAX,p,2560,2));
}
''')
print('PASS map transitions, raw PS1 pointers and truncated exploration masks')

run(section(cd,'#define MAX_DISC_FILES','/* PsyQ libcd') + '''
static int starts,stops,result;
void psx_xa_stop(void){stops++;}
int psx_xa_start(const char *path,int base,int lba,int n,int f,int c){
    starts++;psx_xa_stop();return result;
}
''' + section(cd,'static void start_xa_at','static int cd_exec_cmd') + '''
int main(void){
    language_pack=1;
    g_file_count=2;
    g_files[0].lba_start=100;g_files[0].sectors=50;
    g_files[1].lba_start=150;g_files[1].sectors=20;
    result=-ENOENT;
    start_xa_at(100,1,0);start_xa_at(149,1,0);
    assert(starts==1 && stops==2);
    result=0;start_xa_at(150,1,0);
    result=1;start_xa_at(150,1,0);
    assert(starts==3 && stops==4);
    start_xa_at(170,1,0);
    assert(starts==3 && stops==5);
}
''')
print('PASS Compact XA missing file cache, transient retry and unmapped stream stop')

run((ROOT/'src/ui_update.h').read_text().replace('#pragma once','') + '''
int main(int argc,char **argv){
    char text[512]={0},name[80];
    FILE *fp=fopen(argv[1],"rb");assert(fp);
    assert(fread(text,1,511,fp)>0);fclose(fp);
    ReleaseInfo r;
    assert(parse_release(text,&r));
    package_name(name,sizeof(name),&r,1);assert(strstr(name,".3dsx"));
    package_name(name,sizeof(name),&r,0);assert(strstr(name,".cia"));
    assert(!parse_release("RockMan3DS v1.1.0 11",&r));
    assert(!parse_release("<html>Unavailable</html>",&r));
    assert(!parse_release(strcat(text,"unexpected"),&r));
}
''',ROOT.parent/'docs/update.txt')
print('PASS published update manifest, missing fields and bad responses')

# Test the real staged writer in a disposable directory with a mock transport.
run((ROOT/'src/ui_update.h').read_text().replace('#pragma once','') +
    section('ui_services.h','enum { UPDATE_IDLE','static int update_available') + '''
typedef unsigned char u8;
typedef uint32_t u32;
#define UI_ROOT "./"
#define R_SUCCEEDED(v) ((v)==0)
static ReleaseInfo latest;
static int download_dsx,fail,cancel;
static int cancelled(void){return cancel;}
static int update_get(char *url,u8 *data,u32 cap,u32 *received){
    assert(strstr(url,"/v1.5.1/RockMan3DS-v1.5.1-r13."));
    memset(data,42,cap);
    *received=cap-1-(fail==2);
    return fail!=1;
}
typedef int SHA256_CTX;
static void sha256_init(int *ctx){*ctx=0;}
static void sha256_update(int *ctx,u8 *data,u32 n){assert(n==1024 && data[0]==42);}
static void sha256_final(int *ctx,u8 *out){memset(out,fail==3,32);}
''' + section('ui_services.h','static int download_release','static void update_worker') + '''
int main(void){
    strcpy(latest.tag,"v1.5.1");latest.revision=13;
    for(download_dsx=0;download_dsx<=1;download_dsx++){
        latest.bytes[download_dsx]=1024;
        memset(latest.hash[download_dsx],'0',64);
        fail=1;assert(download_release()==UPDATE_FAILED);
        fail=2;assert(download_release()==UPDATE_MISMATCH);
        fail=3;assert(download_release()==UPDATE_MISMATCH);
        fail=0;cancel=1;assert(download_release()!=UPDATE_SAVED);
        cancel=0;assert(download_release()==UPDATE_SAVED);
        assert(download_release()==UPDATE_EXISTS);
    }
    assert(access("saves",F_OK) && access("CDDATA",F_OK));
    assert(!access("updates/RockMan3DS-v1.5.1-r13.cia",F_OK));
    assert(!access("updates/RockMan3DS-v1.5.1-r13.3dsx",F_OK));
}
''')
print('PASS staged CIA and 3DSX, cancellation, bad digest, truncation, network error and no overwrite')

# Use the same verifier even when FSUSER_UpdateSha256Context is unavailable.
run((ROOT/'src/sha256.c').read_text().replace('#include "sha256.h"',(ROOT/'src/sha256.h').read_text()) + '''
int main(void){
    SHA256_CTX ctx;
    BYTE digest[32];char hex[65];
    sha256_init(&ctx);sha256_update(&ctx,(const BYTE*)"abc",3);sha256_final(&ctx,digest);
    for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",digest[i]);
    assert(!strcmp(hex,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}
''')
print('PASS portable update checksum verifier')

# Use the actual session log code in a disposable working directory.
run(r'''
static FILE *g_log_fp;
#define UI_ROOT "./"
''' + section('main_3ds.c','bool psx_flush_log','static void on_exit_flush_log') +
    section('ui_services.h','static bool copy_boot_log','static bool export_report') + '''
static void boot(const char *base_dir){
''' + section('main_3ds.c','    static const char *logs[]','    atexit') + r'''
}
int main(void){
    for(int i=0;i<7;i++){
        boot(".");
        assert(g_log_fp);
        for(int n=0;n<3000;n++)fputc('0'+i,g_log_fp);
        if(i==6){
            FILE *out=tmpfile();
            assert(out && copy_boot_log(out) && ftell(out)==3000);
            rewind(out);
            for(int n=0;n<3000;n++)assert(fgetc(out)=='6');
            fclose(out);
        }
        fclose(g_log_fp);
    }
    const char *names[]={"boot.log","boot_prev.log","boot_prev2.log","boot_prev3.log","boot_prev4.log"};
    for(int i=0;i<5;i++){
        FILE *f=fopen(names[i],"r");
        assert(f && fgetc(f)=='6'-i);
        fclose(f);
    }
}
''')
print('PASS four previous sessions and multi-block full log export')

if args.build:
    folder=args.build/'obj_r3_st06'
    pair=(folder/'r3_st06_194D8.raw.o.i').read_text()
    assert 'if (other) other->ctl.owner_0 =' in pair
    scene=(folder/'r3_st06_5D20.raw.o.i').read_text()
    assert 'if (wp->child_24) func_80031824(wp->child_24);' in scene
    assert 'if (wp->child_28) wp->child_28->rotation.y = 0;' in scene
    tiles=(args.build/'obj_decomp/code_8001F828.o.i').read_text()
    assert tiles.count('if (!tail) flags &= ~(1u << 28);') == 2
    print('PASS compiled City Hall cleanup, victory actors and linked tile guards')

run('typedef uint64_t u64;\n#define SYSCLOCK_ARM11 60000u\n' +
    section('psx_interp60.c', 'static u64 sample_start;', 'void psx_interp60_reset(void)') + '''
int main(void) {
    for (int i = 0; i < 100; i++) assert(midpoint_budget(i * 2000, 1));
    assert(!midpoint_budget(201000, 0));
    for (int i = 0; i < 4; i++) assert(midpoint_budget(210000 + i * 4000, 1));
    for (int i = 0; i < 90; i++) assert(!midpoint_budget(226000 + i * 2000, 1));
    assert(midpoint_budget(406000, 1));
}
''')
print('PASS New 3DS interpolation pacing, cooldown and retry')
