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


message_check = section('psx_botui.h', 'static inline int psx_message_active', '/* Shared QoL')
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
''' + message_check + section(pad,'static int player_has_control','int psx_can_save_now') + '''
int buttons(int k,int kdown) {
    int psx=look?PAD_L2:0;
''' + section(pad,'    int cstk_x =','    /* Customizable face') + '''
    return psx;
}
int main(void) {
    for (unsigned i=0; i<5; ++i) {
        Moji_flag=(0x08000000u >> i) | 3;
        assert(!player_has_control());
    }
    Moji_flag=0x80000003u;
    assert(!player_has_control());
    Moji_flag=3;
    assert(in_free_gameplay());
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
/* r16 inlines the same operations. This tile bounds test supplies a fixed depth. */
#define gte_inl_ldv0(p) gte_c_ldv0(p)
#define gte_inl_mvmva_rt(x,y,z,s) gte_c_rt()
#define gte_inl_stlvnl(p) gte_c_stlvnl(p)
#define gte_inl_SetTransVector(p) gte_c_SetTransVector(p)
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
    memset(p,0,20);
    seq_track_reset(&g_seqs[0].sub[0]);
    assert(g_seqs[0].sub[0].wait_ticks==7);
    assert(g_seqs[1].sub[0].start[4]==7);
    seq_release(&g_seqs[0]);seq_release(&g_seqs[1]);
    assert(!g_seqs[0].sub_count && !g_seqs[1].in_use);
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
static int g_xa_read_failed;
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
    if (g_xa_read_failed) return NULL;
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
    replace_on_lock=0;g_xa_read_failed=1;
    g_xa_cur_lba=g_xa_next_lba=10;g_xa_stride=8;
    xa_fill_ring_locked(1);
    assert(!g_xa_eof && g_xa_bufs[0].lba==10 && g_xa_next_lba==18);
    assert(g_xa_cur_lba==18 && !g_xa_pcm_ring[0]);
}
''')
print('PASS XA gain, gaps, mono/stereo frames, format retry, EOF')

# Simulate stop/replacement and HOME while the producer is inside fread.
run('''
#define XA_SECTOR_BYTES 2352
#define XA_READ_SECTORS 8
static FILE *g_xa_fp,*g_xa_reading,*replacement;
static int g_xa_base_lba,g_xa_read_failed,attempts;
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
    if(action==3 && ++attempts==1){fputc(1,fp);return 0;}
    if(action==3)assert(ftell(fp)==XA_SECTOR_BYTES);
    if(action==4){attempts++;return 0;}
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
    action=3;g_xa_rbuf_pos=g_xa_rbuf_count;
    assert(*xa_read_next_sector_seq()==42 && attempts==2 && g_xa_cur_lba==2);
    action=4;attempts=0;g_xa_rbuf_pos=g_xa_rbuf_count;
    assert(!xa_read_next_sector_seq() && attempts==3 && g_xa_read_failed);
    assert(!xa_read_next_sector_seq() && attempts==3 && g_xa_cur_lba==2);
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
static int fail_sync, rename_step, fail_at, rollback_fail;
static int rename_test(const char *from, const char *to) {
    ++rename_step;
    if(rename_step==fail_at || (rollback_fail && rename_step==3)){errno=EIO; return -1;}
    return rename(from,to);
}
#define rename rename_test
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
    fail_sync=0;
    for(int i=1;i<=3;i++) {
        rename_step=0; fail_at=i==1?1:2; rollback_fail=i==3;
        fd=psx_mc_open(name,O_WRONLY);assert(fd>=10);
        assert(psx_mc_open(name,O_WRONLY)==-1);
        assert(psx_mc_write(fd,data,sizeof(data))==sizeof(data) && psx_mc_close(fd)==-1);
        fd=psx_mc_open(name,0);assert(fd>=10);
        assert(psx_mc_read(fd,copy,sizeof(copy))==sizeof(copy)&&!memcmp(copy,data,sizeof(copy)));
        assert(!psx_mc_close(fd));
    }
    assert(access(name,F_OK) && mc_verify_save_integrity("BASLUS-00603-DASH00.bak"));
    struct DIRENTRY de;
    assert(firstfile("bu00:*",&de)&&!strcmp(de.name,name)&&!nextfile(&de));
    fd=psx_mc_open(name,0);
    assert(psx_mc_read(fd,copy,sizeof(copy))==sizeof(copy)&&!memcmp(copy,data,sizeof(copy)));
    assert(!psx_mc_close(fd));
    assert(!truncate("BASLUS-00603-DASH00.bak",128));
    assert(psx_mc_open(name,0)==-1 && !firstfile("bu00:*",&de));
}
''', args.save.resolve())
    print('PASS save round-trip, truncation, corruption, ENOSPC, rename and rollback failure, backup-only enumeration and read')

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
    assert(!strcmp(psx_cd_missing_asset(),"disc_lba.txt"));
    index_incomplete=0;
    assert(!strcmp(psx_cd_missing_asset(),"a"));
    uint8_t buf[2048];
    assert(!read_lba_user_data(10,buf));
    make_data("a",2049);
    assert(!read_lba_user_data(11,buf));
    assert(!strcmp(psx_cd_missing_asset(),"a"));
    make_data("a",2050);
    assert(!strcmp(psx_cd_missing_asset(),"b"));
    strcpy(g_files[1].path,"compact.XA");assert(!psx_cd_missing_asset());
    strcpy(g_files[1].path,"logo.STR");assert(!psx_cd_missing_asset());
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
run(section(gpu,'#define TEX_NORMAL_SLOTS','typedef struct {') +
    '''
typedef int C3D_Tex;
''' + section(gpu,'typedef struct {\n    uint32_t key;', '/* 1 MB PS1 shadow') + '''
static TexCacheEntry g_tex_cache[TEX_CACHE_SLOTS];
static int8_t g_tex_hash[TEX_HASH_SIZE];
static uint32_t g_vram_gen = 1, g_last_tex_key = 0xFFFFFFFFu, g_last_tex_win = 0xFFFFFFFFu, g_last_tex_vram_gen = 0;
static int g_last_tex_slot = -1;
static int g_tex_slot_cap=TEX_NORMAL_SLOTS;
static bool g_tex_alloc_blocked;
static unsigned g_window, g_pass=1, available=8000000;
#define linearSpaceFree() available
#define compute_page_gen(x) 0
#define compute_clut_gen(x,y) 0
#define refresh_tex_if_dirty(...) ((void)0)
#define ensure_frame_began() ((void)0)
#define update_tex_alpha_flags(...) ((void)0)
#define decode_vram_page_to_c3d(...) ((void)0)
#define C3D_TexInit(...) 1
#define C3D_TexSetFilter(...) ((void)0)
#define C3D_TexSetWrap(...) ((void)0)
#define GPU_TEXTURE_FILTER_PARAM int
#define g_3ds_smooth_tex 0
#define GPU_LINEAR 0
#define GPU_NEAREST 1
''' + section(gpu,'static inline void tex_hash_insert','/* --- Hardware Top-Screen BMP') + '''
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
enum {UPDATE_EXISTS=5,UPDATE_UNAVAILABLE=2,REPORT_HOME=0};
struct {int revision;} latest;
int report_screen;
static int report_hit(int x,int y){return y<36 && x>=236?74:-1;}
static void report_action(int id){}
static void report_init(void){}
static void report_info(const char *s){}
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
''' + message_check + (ROOT/'src/ui_touch.h').read_text().split('#include "code_8005C258.h"')[1] + '''
#define poll psx_botui_handle_touch
int tap(int x,int y){
    poll(1,1,0,x,y);
    return poll(0,0,1,0,0);
}
int main(void){
    Moji_flag=0x88000003u;assert(current_ui_mode()==TALK);
    Moji_flag=3;assert(current_ui_mode()==PLAY);
    Moji_flag=0;
    finds.room_count=5;finds.rooms[64]=1u<<2;
    progress=count_finds(&finds,0,0,Sce_flag);
    Game_work.routine_0=0;
    tap(25,160);assert(tab==STATUS);
    tap(25,211);assert(tab==OPTIONS && psx_ui_modal());
    tap(96,16);assert(page==QUIT_CONFIRM && !g_3ds_quit_requested);
    tap(90,200);assert(page==HOME && !g_3ds_quit_requested);
    tap(96,16);tap(250,200);assert(g_3ds_quit_requested);
    g_3ds_quit_requested=0;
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
    tap(170,214);assert(page==UPDATES && checks==1);
    tap(250,210);assert(checks==2 && !downloads);
    tap(165,162);assert(!confirm_download);
    available=1;tap(165,162);assert(confirm_download && !downloads);
    tap(130,210);assert(!confirm_download && !downloads);
    tap(165,162);tap(265,20);assert(!confirm_download && page==UPDATES);
    tap(165,162);tap(255,210);assert(downloads==1 && !confirm_download);
    checking=1;tap(165,162);tap(255,210);assert(downloads==1 && checks==2);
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

if args.build:
    ending = (args.build / 'obj_r3_st1b/r3_st1b_E5C.raw.o.i').read_text()
    assert 'if (child) { child->routine_1 = 1; child->routine_2 = 0; }' in ending
    assert 'if (wp->child_38) func_80031824(wp->child_38);' in ending
    start = ending.index('void func_80101724(STAGE_ROOM *wp)\n{')
    stop = ending.index('\n}', start) + 2
    run('''
typedef struct {
    int routine_1, routine_2, be_flag;
    struct { struct { int y; } v; } position_fixed;
} STAGE_OBJ;
typedef struct { int frame_10; STAGE_OBJ *child_2C, *child_38; } STAGE_ROOM;
''' + ending[start:stop] + '''
int main(void) {
    for (int present = 0; present <= 1; ++present) {
        STAGE_OBJ actor = {0}, extra = {.be_flag=7};
        STAGE_ROOM room = {0, &actor, present ? &extra : NULL};
        func_80101724(&room);
        assert(actor.routine_1 == 5 && extra.be_flag == (present ? 5 : 7));
        room.frame_10 = 200;
        func_80101724(&room);
        assert(actor.routine_2 == 1);
        room.frame_10 = 351;
        func_80101724(&room);
        assert(!actor.routine_1 && !actor.routine_2);
    }
}
''')
    print('PASS post-Juno scene with and without the optional actor')

if args.build:
    sound = (args.build / 'obj_decomp/sound.o.i').read_text()
    start = sound.index('void Sound_stage_check(void)\n{')
    stop = sound.index('\n}', start) + 2
    run('''
typedef uint16_t uint16;
typedef int32_t sint32;
typedef void (*SOUND_FUNC)(int);
static SOUND_FUNC Sound_stage_func_tbl[4];
static uint16 *Sound_stage_id_tbl[4];
static int D_800C356E=3, D_800C356F=1, D_80098958, fades;
static struct { int stage_no, area_no; } Game_work={2,1};
static void Sound_fade_start(int ticks) { assert(ticks==16); ++fades; }
''' + sound[start:stop] + '''
int main(void) {
    uint16 destination[]={0,42}, source[]={0,42};
    Sound_stage_id_tbl[3]=destination;
    Sound_stage_check();
    assert(fades==1 && D_80098958==0x800);
    Sound_stage_id_tbl[2]=source;
    D_80098958=0;
    Sound_stage_check();
    assert(fades==1 && !D_80098958);
    source[1]=43;
    Sound_stage_check();
    assert(fades==2 && D_80098958==0x800);
    Sound_stage_id_tbl[3]=NULL;
    Sound_stage_check();
    assert(fades==3);
}
''')
    print('PASS Kattelox transition with missing, matching and changed music lists')

if args.build:
    for stage, offset in [('09', '5658'), ('1d', '7788')]:
        path = args.build / f'obj_r3_st{stage}/r3_st{stage}_{offset}.raw.o.i'
        source = path.read_text()
        end = source.index('func_80031988(((STAGE_OBJ **)&ext->effect_50)[i]);')
        start = source.rindex('while (', 0, end)
        cleanup = source[start:source.index('}', end) + 1]
        run('''
typedef int STAGE_OBJ;
typedef struct { STAGE_OBJ *effect_50[4]; } Effects;
static int remaining;
static void func_80031988(STAGE_OBJ *p) {
    assert(remaining > 0 && p && *p == remaining - 1);
    remaining--;
}
int main(void) {
    int ids[] = {0,1,2,3};
    for (int failed = 0; failed < 4; failed++) {
        Effects pool = {0}, *ext = &pool;
        int i;
        for (i = 0; i < failed; ++i) pool.effect_50[i] = &ids[i];
        remaining = failed;
''' + cleanup + '''
        assert(!remaining);
    }
}
''')
    print('PASS Sub-City and stage 09 cleanup at all four effect allocation failures')

if args.build:
    scene = (args.build / 'obj_decomp/scene.o.i').read_text()
    def scene_function(signature):
        start = scene.index(signature + '\n{')
        return scene[start:scene.index('\n}', start) + 2]
    run('''
typedef int16_t sint16;
typedef int32_t sint32;
typedef uint32_t uint32;
typedef struct { int flags; } MODEL_WORK;
typedef struct { int index_00, fail; } SCENE_OBJ_ENT;
typedef struct { int count; SCENE_OBJ_ENT *ents; } SCENE_OBJ_LIST;
struct { void *obj_24[16]; } Scene_work;
MODEL_WORK old={0x21}, fresh={0x21}, *D_800ACD40[32];
uint32 D_800988E8;
void *Scene_obj_ent_open(SCENE_OBJ_ENT *ent) {
    if(ent->fail) return NULL;
    return Scene_work.obj_24[ent->index_00]=&fresh;
}
''' + scene_function('void Scene_obj_list_open(SCENE_OBJ_LIST *list)') +
    scene_function('void obj_list_ent_open(SCENE_OBJ_LIST *list, sint32 n)') +
    scene_function('MODEL_WORK *func_8001EB98(SCENE_OBJ_ENT *ent)') + '''
int main(void) {
    SCENE_OBJ_ENT entries[]={{0,1},{1,1},{2,0}};
    SCENE_OBJ_LIST list={3,entries};
    SCENE_OBJ_ENT invalid={16,0};
    assert(!func_8001EB98(&invalid));
    obj_list_ent_open(&list,-1);
    obj_list_ent_open(&list,3);
    Scene_work.obj_24[1]=&old;
    Scene_obj_list_open(&list);
    assert(!D_800ACD40[0] && !D_800ACD40[1] && D_800ACD40[2]==&fresh);
    assert(D_800988E8==0x20000000u && fresh.flags==1 && old.flags==0x21);
    obj_list_ent_open(&list,1);
    assert(!D_800ACD40[1] && D_800988E8==0x20000000u);
    assert(!func_8001EB98(&entries[1]) && Scene_work.obj_24[1]==&old);
    entries[1].fail=0;
    assert(func_8001EB98(&entries[1])==&fresh && Scene_work.obj_24[1]==&old);
    obj_list_ent_open(&list,1);
    assert(D_800ACD40[1]==&fresh && D_800988E8==0x60000000u);
}
''')
    print('PASS failed scene allocations with empty and previously occupied slots')

# Exercise the production relocator on the loop that made the cockpit
# transparent, a nearby real script pointer, and an unrelated overlay.
run('#undef psx_logf\n#include "' + str(ROOT / 'src/psx_mem.h') + '"\n' + '''
uint8_t g_psx_ram[2 * 1024 * 1024];
void *psx_lookup_func(uint32_t addr) { return NULL; }
void *psx_lookup_cvar(uint32_t addr) { return NULL; }
static void *bsearch_reloc(const PsxRelocEntry *p, size_t count, uint32_t addr) { return NULL; }
''' + section('psx_mem.c', 'static void relocate_overlay_data(', 'static void psx_activate_r3_sup(') + '''
int main(void) {
    const uint32_t table = 0x80107d0c, first = table - 0x1b8;
    PsxOverlayDesc ovl = {.data_vram_start=first-4, .data_vram_end=table+4, .palette_table=table};
    uint32_t input[112], out[112], ram=0;
    for (int i=0; i<111; i++) input[i]=0x80081730;
    input[111]=first;
    uint8_t *base=g_psx_ram+(first-4-0x80000000);
    memcpy(base,input,sizeof input);
    relocate_overlay_data(&ovl,0x80100000,first-4,NULL,NULL,&ram);
    memcpy(out,base,sizeof out);
    assert(ram==2 && out[0]==(uint32_t)(uintptr_t)(g_psx_ram+0x81730));
    assert(!memcmp(out+1,input+1,110*4));
    assert(out[111]==(uint32_t)(uintptr_t)(base+4));
    ovl.palette_table=0;
    memcpy(base,input,sizeof input);
    relocate_overlay_data(&ovl,0x80100000,first-4,NULL,NULL,&ram);
    assert(ram==112);
    ovl.stage_no=4; ovl.data_vram_start=0x8010b6c0; ovl.data_vram_end=0x8010b6cc;
    uint32_t packed[3]={0x800a01da,0x800a01da,0x800a01da};
    memcpy(g_psx_ram+0x10b6c0,packed,sizeof packed);
    relocate_overlay_data(&ovl,0x80100000,0x8010a524,NULL,NULL,&ram);
    memcpy(packed,g_psx_ram+0x10b6c0,sizeof packed);
    assert(ram==2 && packed[1]==0x800a01da && packed[0]==packed[2]);
    ovl.stage_no=5;
    relocate_overlay_data(&ovl,0x80100000,0x8010a524,NULL,NULL,&ram);
    assert(ram==1);
}
''')
print('PASS packed palette loop, both relocation boundaries and non-palette overlays')

if args.build and args.sd:
    reloc=(args.build/'psx_reloc_table.c').read_text()
    rows=re.findall(r'\{ "r3_(st[0-9a-f]{2})", [^\n]+, 0x([0-9A-F]{8})u \}',reloc)
    palettes=[(name,int(addr,16)) for name,addr in rows if int(addr,16)]
    assert len(palettes)==16
    for name,table in palettes:
        data=(args.sd/'CDDATA/DAT'/(name.upper()+'.BIN')).read_bytes()
        offset=table-0x80100000+2048
        pointers=struct.unpack_from('<27I',data,offset)
        assert pointers[0]==table-0x1b8 and pointers==tuple(sorted(pointers))
        for ptr,end in zip(pointers,pointers[1:]+(table,)):
            assert ptr%4==0 and ptr<end<=table
            assert data[offset+end-table-1] & 0x80
    print('PASS all 16 stage palette tables and 432 script boundaries')

if args.build:
    for stage in ('03','04','05'):
        unit=(args.build/f'obj_r3_st{stage}/stcom36.raw.o.i').read_text()
        assert 'void *Scene_obj_ent_open(STCOM36_SPAWN *entry);' in unit
        spawn=unit[unit.index('void stcom36_func_0028(sint8 room)\n{'):]
        spawn=spawn[:spawn.index('\n}')+2]
        run('''
typedef signed char sint8;
typedef short sint16;
typedef int sint32;
typedef struct { unsigned index_0, fail; } Entry;
typedef struct { int count; Entry *list; } STCOM36_ROOM;
typedef struct { unsigned flags; } Actor;
struct { Actor *obj_24[32]; } Scene_work;
STCOM36_ROOM stcom36_E_0000[1];
Actor old={0x21}, fresh={0x21}, *stcom36_E2_0000[32];
unsigned stcom36_D_0000;
void *Scene_obj_ent_open(Entry *e) {
    assert(e->index_0<32);
    if(e->fail) return NULL;
    return Scene_work.obj_24[e->index_0]=&fresh;
}
''' + spawn + '''
int main(void) {
    Entry data[]={{0,1},{1,1},{32,0},{2,0},{2,1}};
    stcom36_E_0000[0]=(STCOM36_ROOM){5,data};
    stcom36_E2_0000[1]=Scene_work.obj_24[1]=&old;
    stcom36_func_0028(0);
    assert(!stcom36_E2_0000[0] && !stcom36_E2_0000[1]);
    assert(stcom36_E2_0000[2]==&fresh && fresh.flags==1 && old.flags==0x21);
    assert(stcom36_D_0000==0x20000000u);
}
''')
    print('PASS three compiled room spawners with failed, stale, duplicate and invalid slots')

run('''
#include <math.h>
#define MAX_SEQ_SLOTS 8
#define MAX_SEP_SUBSEQS 16
#define NDSP_SEQ_FIRST 0
#define NDSP_SEQ_COUNT 3
#define ndspChnSetRate(...) ((void)0)
#define ndspChnWaveBufClear(...) ((void)0)
#define seq_note_on(...) ((void)0)
static uint8_t g_psx_ram[2 * 1024 * 1024];
static int g_ndsp_ready;
typedef struct { int active, seq_slot, seq_sub, midi_ch; float unbent_rate; } NdspVoiceState;
static NdspVoiceState g_voices[3];
''' + section(snd,'/* --- PS1 SEQ / SEP MIDI Sequencer','/* The DSP may not have started') +
    section(snd,'static void seq_step_track','/* --- PS1 CD-XA') + '''
int main(void) {
    const uint8_t partial[]={0xff,0x51,0,0};
    for(int n=0;n<=4;n++) {
        SeqTrack t={.cur=partial,.end=partial+n,.valid=1,.playing=1};
        g_voices[0]=(NdspVoiceState){1,1,2};
        g_voices[1]=(NdspVoiceState){1,1,3};
        g_voices[2]=(NdspVoiceState){1,2,2};
        seq_step_track(1,2,&t,0);
        assert(t.eos && !t.playing && !g_voices[0].active);
        assert(g_voices[1].active && g_voices[2].active);
    }
}
''')
print('PASS truncated sequence releases only affected voices')

if args.sd:
    # Check the packed actor exception against both US variants. A list
    # pointer relocates, while the entry's field_08 remains four parameters.
    for filename in ('ST04.BIN', 'ST04B.BIN'):
        data=(args.sd/'CDDATA/DAT'/filename).read_bytes()
        base=struct.unpack_from('<I',data,12)[0]
        count,entries=struct.unpack_from('<II',data,2048+0xc010+56*8)
        assert count==9 and entries+8==0x8010b6c4
        assert struct.unpack_from('<I',data,2048+entries-base+8)[0]==0x800a01da
    print('PASS both US stage 04 packed actor records')

    # Only check metadata. Some original containers include unused tracks
    # after the advertised ones, so avoid requiring equality with file size.
    total=declared=0
    for file in (args.sd/'CDDATA/DAT').glob('*.BIN'):
        data=file.read_bytes()
        for offset in range(2048,len(data)-4,2048):
            if data[offset:offset+4]!=b'pQES': continue
            kind,size,_,_,_,tracks=struct.unpack_from('<6I',data,offset-2048)
            if kind!=8: continue
            assert 0<tracks<=16 and offset+size<=len(data),file
            at=offset+6
            for track in range(tracks):
                assert at+13<=offset+size
                length=struct.unpack_from('>I',data,at+9)[0]
                at+=13+length
                assert length and at<=offset+size,(file,offset,track)
            total+=1
            declared+=tracks
    assert total and declared
    print('PASS',total,'sequence containers and',declared,'declared track extents')

if args.build:
    def stage_body(stage, name, func):
        unit=(args.build/f'obj_r3_st{stage}'/(name+'.raw.o.i')).read_text()
        start=re.search(r'void '+re.escape(func)+r'\([^;{}]*\)\n\{',unit).start()
        return unit[start:unit.index('\n}',start)+2]+'\n'

    run('''
typedef struct { int be_flag,id,value_4,type,value_5; } ST00_EVENT;
typedef struct { int routine_1,routine_2; } Actor;
typedef struct { int frame_10; Actor *child_24,*child_40,*child_44,*child_48; } STAGE_ROOM;
static ST00_EVENT events[3];
static int attempts,miss,D_80122424;
static ST00_EVENT *Open_EVE_WORK(void) {
    int i=attempts++; assert(i<3); return (miss&(1<<i))?NULL:&events[i];
}
''' + stage_body('00','r3_st00','func_80100A94') + '''
int main(void) {
    for(miss=0;miss<8;miss++) {
        STAGE_ROOM room={0}; attempts=D_80122424=0;
        memset(events,0,sizeof events);
        for(;room.frame_10<=49;room.frame_10++) func_80100A94(&room);
        assert(attempts==3 && D_80122424==1);
        for(int i=0;i<3;i++) assert(events[i].id==((miss&(1<<i))?0:i==2?4:3));
    }
}
''')
    print('PASS tutorial timeline through frame 49 with all eight event allocation combinations')

    run('''
typedef struct { int flags; } ST04_SLOT;
typedef struct { ST04_SLOT *slot_1C; int routine_0; } ST04_EV;
static int D_80111D2C, full=1;
static ST04_SLOT actor={0x25};
static ST04_SLOT *Scene_obj_ent_open(int id){return full?NULL:&actor;}
''' + stage_body('04','r3_st04_A248','func_8010A284') + '''
int main(void) {
    ST04_EV ev={0};
    func_8010A284(&ev);
    assert(!ev.routine_0 && !ev.slot_1C);
    full=0;
    func_8010A284(&ev);
    assert(ev.routine_0==1 && ev.slot_1C==&actor && actor.flags==5);
}
''')
    print('PASS required ST04 actor retries after a full pool')

    gate=lambda name: stage_body('1a','r3_st1a_CBC','func_8010'+name)
    run('''
typedef int sint16;
typedef unsigned char uint8;
typedef struct {
 int be_flag,id,type,flags,work_id,routine_1,live;
 struct { int y,z; } rotation, position;
 struct { struct {int work_0;} b; } u_C;
 struct { int value; } value_48;
} STAGE_OBJ;
typedef STAGE_OBJ STAGE_FX;
typedef struct {
 int frame_10;
 union {
  struct { STAGE_OBJ *child_24,*child_28,*child_2C,*child_30,*child_34,*child_38,*child_3C,*child_40; };
  STAGE_OBJ *child[8];
 };
 STAGE_FX *fx_A0;
} ST1A_ROOM_FX;
typedef ST1A_ROOM_FX STAGE_ROOM,ST1A_ROOM;
static STAGE_OBJ pool[16],Player_work;
static struct {int flags_0;} D_800BBA90[4];
static int D_800BBA9E,D_800BBA9C,D_800BBA94,D_800BBA98,D_800BBAC8,D_800BBAD4,D_800BBAD6;
static int D_800BBACC,D_800BBAD0,D_800BBB00,D_800BBB0C,D_800BBB0E,D_800BBB04,D_800BBB08,D_800BBB38;
static int D_8012F7B8=4,D_8012F7CC=5,D_8012F7E0=6,D_8012F7F4=7,D_8012F808[7]={8,9,10,11,12,13,14};
static int miss,fx,last,fade;
static void *take(int i) {
    if(miss&(1<<i))return NULL;
    assert(!pool[i].live);
    pool[i].live=1;return &pool[i];
}
static void *func_80031618(void){return take(fx++);}
static void *Scene_obj_ent_open(int *id){return take(*id);}
static void dispose(STAGE_OBJ *obj){assert(obj && obj->live);obj->live=0;}
#define func_80031824 dispose
#define func_80031988 dispose
#define func_80031A4C dispose
#define func_80102590(x) (last=(x))
#define func_801025F4(...) ((void)0)
#define Fade_start(x) (fade=(x))
''' + ''.join(gate(x) for x in ('282C','2CC8','2DD8','2E8C','2F20','2FEC','30A8','30EC','317C')) +
    gate('31C8').split('case 1:')[0] + '''
    }
}
int main(void) {
    for(miss=0;miss<(1<<15);miss++) {
        STAGE_ROOM r={0};
        fx=last=fade=0;
        r.fx_A0=r.child_28=r.child_2C=&pool[15];
        func_80102CC8(&r); func_80102DD8(&r);
        func_80102E8C(&r); r.frame_10=1;func_80102E8C(&r);r.frame_10=0;
        func_80102F20(&r); r.frame_10=1;func_80102F20(&r);r.frame_10=0;
        func_80102FEC(&r); r.frame_10=1;func_80102FEC(&r);r.frame_10=0;
        func_801030A8(&r);
        assert(last==10 && fx==4);
        for(int i=1;i<=7;i++)r.child[i]=&pool[15];
        func_801030EC(&r);func_8010317C(&r);
        r.frame_10=120;func_8010317C(&r);assert(fade==8);
        r.frame_10=0;func_801031C8(&r);assert(fade==2 && last==15);
        for(int i=0;i<16;i++)assert(!pool[i].live);
    }
}
''')
    print('PASS Main Gate timed actor and effect cleanup across 32768 allocation masks')

    unit=(args.build/'obj_r3_st0c/r3_st0c.raw.o.i').read_text()
    start=unit.index('owner = (ST0C_VIEW *)Open_SHL_WORK();')
    end=unit.index('owner->position.x',start)
    run('''
typedef struct { int id; } ST0C_VIEW;
static ST0C_VIEW slot, stale, *D_801129A0=&stale;
static int busy=1;
static ST0C_VIEW *Open_SHL_WORK(void) { return busy ? 0 : &slot; }
static void begin(void) {
    ST0C_VIEW *owner;
''' + unit[start:end] + '''
}
int main(void) {
    begin();
    assert(D_801129A0==&stale && !stale.id && !slot.id);
    busy=0;
    begin();
    assert(D_801129A0==&slot && slot.id==0x11 && !stale.id);
}
''')
    print('PASS ST0C owner initialization after failed allocation and retry')

    scenes=['func_80100'+suffix for suffix in
            ('31C','3A0','4A0','4EC','534','55C','610','758','7B8','7E0')]
    run('''
typedef struct {
    unsigned be_flag,routine_1,routine_2,work_1,rot_y_56,value_110;
    struct { struct { unsigned x,z; } v; } position_fixed;
} STAGE_WORK;
typedef struct {
    int frame_10;
    STAGE_WORK *child_24,*child_28,*child_2C,*child_30,*child_34,*child_38;
} STAGE_ROOM_WORK;
static int fades, cameras;
static void Fade_start(int n){assert(n==11); ++fades;}
static void func_801002B8(int n){cameras=cameras*10+n+1;}
''' + ''.join(stage_body('15','r3_st15',f) for f in scenes) + '''
int main(void){
    void (*steps[])(STAGE_ROOM_WORK *)={''' + ','.join(scenes) + '''};
    for(int mask=0;mask<64;mask++){
        STAGE_WORK actors[6]={0}, *p[6];
        for(int i=0;i<6;i++) p[i]=(mask&(1<<i))?0:&actors[i];
        STAGE_ROOM_WORK room={0,p[0],p[1],p[2],p[3],p[4],p[5]};
        fades=cameras=0;
        for(unsigned i=0;i<sizeof steps/sizeof steps[0];i++)
            for(room.frame_10=0;room.frame_10<=0x352;room.frame_10++) steps[i](&room);
        assert(fades==1 && cameras==21212);
        assert(actors[0].routine_1==(p[0]?8:0));
        assert(actors[1].routine_1==(p[1]?2:0));
        assert(actors[3].value_110==(p[3]?9:0));
    }
}
''')
    print('PASS ST15 ending camera, actors and fade with all 64 missing-actor combinations')

    scene=(args.build/'obj_decomp/scene.o.i').read_text()
    begin=scene.index('void func_8001E550(void)\n{')
    run('''
typedef struct { int vx,vy,vz; } VECTOR;
typedef struct { VECTOR pos_l; } MODEL_WORK;
typedef struct {
    unsigned char follow_03,obj_09,mode_08;
    VECTOR pos_10,ofs_A0,ofs_B0,ang_40,tgt_70;
} SCENE_CAM_WORK;
static SCENE_CAM_WORK Sce_camera_work;
static struct { void *obj_24[16]; } Scene_work;
static VECTOR view;
static int angles, targets;
static void func_80038324(VECTOR *p,int z,int x,int y){view=*p; angles++;}
static void func_800384A4(VECTOR *p,VECTOR *t){view=*p; targets++;}
''' + scene[begin:scene.index('\n}',begin)+2] + '''
int main(void){
    SCENE_CAM_WORK *cp=&Sce_camera_work;
    MODEL_WORK actor={{7<<16,8<<16,9<<16}};
    cp->pos_10=(VECTOR){1<<16,2<<16,3<<16};
    cp->ofs_B0=(VECTOR){3<<16,3<<16,3<<16};
    cp->follow_03=1;
    for(int i=0;i<256;i++){
        cp->obj_09=i;
        cp->mode_08=i&1;
        func_8001E550();
        assert(view.vx==1 && view.vy==2 && view.vz==3);
    }
    assert(angles==128 && targets==128);
    cp->obj_09=15;
    Scene_work.obj_24[15]=&actor;
    func_8001E550();
    assert(view.vx==10 && view.vy==11 && view.vz==12);
    Scene_work.obj_24[15]=0;
    func_8001E550();
    assert(view.vx==10 && view.vy==11 && view.vz==12 && targets==130);
}
''')
    print('PASS cutscene camera across all 256 target indices, late spawn and removal')

run('''
static int16_t g_clip_x, g_clip_y, g_clip_w, g_clip_h;
static int bounds[4];
#define GPU_SCISSOR_NORMAL 1
static void C3D_SetScissor(int mode,int l,int y0,int r,int y1){
    assert(mode==GPU_SCISSOR_NORMAL);
    bounds[0]=l;bounds[1]=y0;bounds[2]=r;bounds[3]=y1;
}
''' + section(gpu,'static void set_clip_corner','static inline uint32_t min_ot_words') + '''
int main(void) {
    int r=320,b=240;
    set_clip_corner(0xe3000000u | 32 | (276<<10),0,256,0,&r,&b);
    assert(g_clip_x==32 && g_clip_y==20 && g_clip_w==288 && g_clip_h==220);
    set_clip_corner(0xe4000000u | 31 | (265<<10),0,256,0,&r,&b);
    assert(!g_clip_w && !g_clip_h);
    set_clip_corner(0xe3000000u | 984 | (256<<10),0,256,1,&r,&b);
    assert(g_clip_x==-40 && g_clip_w==72 && g_clip_h==10);
    set_clip_corner(0xe4000000u | 359 | (495<<10),0,256,1,&r,&b);
    assert(g_clip_w==400 && g_clip_h==240);
    for(int page=0;page<=256;page+=256)for(int wide=0;wide<=1;wide++){
        /* Actual left-aligned Memory card 1 box, and its right-side mirror. */
        for(int x=40;x<=160;x+=120){
            set_clip_corner(0xe3000000u | x | ((page+68)<<10),0,page,wide,&r,&b);
            set_clip_corner(0xe4000000u | (x+119) | ((page+79)<<10),0,page,wide,&r,&b);
            apply_top_scissor(240-b,40+g_clip_x,240-g_clip_y,40+r);
            assert(bounds[0]==160 && bounds[2]==172);
            for(int px=0;px<400;px++)
                assert((399-px>=bounds[1] && 399-px<bounds[3])==(px>=40+x && px<160+x));
        }
    }
}
''')
print('PASS separate draw-area commands, empty bounds, negative widescreen origin and page offset')

# Exercise the submission code itself, including the final clamp and rotation.
# Each axis is independent, so sweep all intervals without a Cartesian product.
run('''
static int16_t g_clip_x, g_clip_y, g_clip_w, g_clip_h;
static int bounds[4];
#define GPU_SCISSOR_NORMAL 1
static void C3D_SetScissor(int mode,int l,int bottom,int r,int top) {
    assert(mode==GPU_SCISSOR_NORMAL);
    bounds[0]=l; bounds[1]=bottom; bounds[2]=r; bounds[3]=top;
}
''' + section(gpu,'static void set_clip_corner','static inline uint32_t min_ot_words') + '''
static void check(int page,int g_3ds_widescreen,int x,int y,int end_x,int end_y) {
    int right=320,bottom=240;
    set_clip_corner(0xe3000000u | (x&1023) | ((page+y)<<10),0,page,g_3ds_widescreen,&right,&bottom);
    set_clip_corner(0xe4000000u | ((end_x-1)&1023) | ((page+end_y-1)<<10),0,page,g_3ds_widescreen,&right,&bottom);
    struct Batch {int clip_x,clip_y,clip_w,clip_h;} batch={g_clip_x,g_clip_y,g_clip_w,g_clip_h};
    const struct Batch *b=&batch;
    int prev_cx=-32768,prev_cy=-32768,prev_cw=-1,prev_ch=-1;
    int last_sc_l=-1,last_sc_b=-1,last_sc_r=-1,last_sc_t=-1;
    int min_sc_l=0,max_sc_t=400,sc_empty=1;
    bounds[0]=-1;
''' + section(gpu,'if (b->clip_x != prev_cx','if (sc_empty) continue;') + '''
    assert(!sc_empty);
    if (g_3ds_widescreen && x==0 && end_x==320) {x=-40; end_x=360;}
    assert(240-bounds[2]==y && 240-bounds[0]==end_y);
    assert(400-bounds[3]==40+x && 400-bounds[1]==40+end_x);
}
int main(void) {
    for(int page=0;page<=256;page+=256)for(int wide=0;wide<=1;wide++) {
        int pad=wide?40:0;
        for(int x=-pad;x<320+pad;x++)for(int end=x+1;end<=320+pad;end++)
            check(page,wide,x,68,end,80);
        for(int y=0;y<240;y++)for(int end=y+1;end<=240;end++)
            check(page,wide,37,y,246,end);
    }
}
''')
print('PASS every visible horizontal and vertical clip interval on both pages in 4:3 and widescreen')

if args.build:
    run('''
typedef unsigned char uint8;
typedef struct {
    int be_flag,routine_1,routine_2;
    struct { struct {int x,y,z,pad;} v; } position_fixed,scale;
    struct { struct {int work_1;} b; } u_C;
} STAGE_OBJ;
typedef struct {
    int frame_10;
    STAGE_OBJ *child_24,*child_28,*child_2C,*child_30,*child_34;
} STAGE_ROOM;
static struct { int flags_0; } D_800BBA90[1];
static int D_800BBB00,D_8010A5F0,D_8010A5EC,D_8010A5E8,D_800BBAC8,D_8010A5E4,D_8010A5F4;
static int D_800BBAD0,D_800BBA98,D_800BBAB0,D_800BBC18,D_800BBCC0,room;
static STAGE_OBJ *D_8010A5D4;
static void func_801002C8(int n) {room=n;}
static void Obj_work_flag_change(int a,int b) {assert(a==64 && b==128);}
''' + stage_body('02','r3_st02','func_80100450') + stage_body('02','r3_st02','func_80100728') + '''
int main(void){
    for(int mask=0;mask<64;mask++){
        STAGE_OBJ actors[6]={0}, *a[6];
        for(int i=0;i<6;i++) a[i]=(mask&(1<<i))?0:&actors[i];
        STAGE_ROOM w={0,a[0],a[1],a[2],a[3],a[4]};
        D_8010A5D4=a[5];
        actors[5].u_C.b.work_1=1;
        room=0;
        for(;w.frame_10<=0x15D;w.frame_10++) func_80100450(&w);
        assert(!D_8010A5E4 && actors[5].u_C.b.work_1==(!a[5]));
        assert(actors[3].scale.v.pad==(a[3]?0x1884:0));
        w.frame_10=0;
        func_80100728(&w);
        assert(room==1 && D_800BBAB0==-80);
        for(int i=0;i<5;i++) assert(actors[i].be_flag==((i!=3 && a[i])?2:0));
    }
}
''')
    print('PASS Kattelox exterior and cockpit switch for all 64 actor and effect combinations')

# Failed refreshes must not offer a stale download or erase an earlier result.
run((ROOT/'src/ui_update.h').read_text().replace('#pragma once','') +
    (ROOT/'src/update_http.h').read_text().replace('#pragma once','') + '''
typedef unsigned char u8;
typedef uint32_t u32;
#define UI_REVISION 13
static ReleaseInfo latest,incoming;
static int update_done,update_result,download_job,checking,mode,network_status;
static int cancelled(void){return 0;}
static int called;
static int download_release(void){called++;return -1;}
static int update_get(char *url,u8 *buf,u32 capacity,u32 *got){
    assert(!strcmp(url,"https://phantaaura.github.io/RockMan3DS/update.txt") || !strcmp(url,UPDATE_MIRROR));
    if(mode==1 || (mode==3 && strcmp(url,UPDATE_MIRROR))){network_status=NET_TLS;return 0;}
    network_status=NET_OK;
    const char *text="RockMan3DS v1.5.2 14\\n1778112 "
        "fe172c33b656651375622f822636709176601354a2a36bcae3d027a4cca18516\\n2588692 "
        "4de9a0235feeffb419e519b23ce231e56a5a6a05185eebf076a42001f96e88b1\\nNotes";
    *got=strlen(text);
    assert(*got<capacity);
    memcpy(buf,text,*got);
    if(mode==2)buf[6]=0;
    return 1;
}
''' + section('ui_services.h','enum { UPDATE_IDLE','static int cancelled') +
    section('ui_services.h','static void update_worker','static void start_update') + '''
static int update_thread;
#define R_SUCCEEDED(x) ((x)==0)
static int threadJoin(int t,uint64_t delay){return 0;}
static void threadFree(int t){}
static void psx_botui_invalidate(void){}
''' +
    'static void finish_update' + (ROOT/'src/ui_services.h').read_text().split('static void finish_update',1)[1] + '''
int main(void) {
    for(int i=0;i<4;i++){
        mode=i;checking=1;update_done=0;
        update_worker(NULL);
        finish_update(false);
        assert(!checking && latest.revision==14 && !called);
        assert(update_available()==(mode==0 || mode==3));
        assert(update_result==((mode==1 || mode==2)?UPDATE_UNAVAILABLE:UPDATE_READY));
        assert(network_status==(mode==1?NET_TLS:NET_OK));
    }
}
''')
print('PASS live-format update state, failed refresh, malformed reply and successful retry')

run((ROOT/'src/report_format.h').read_text().replace('#pragma once','') + r'''
int main(void){
    char out[REPORT_LIMIT+1];bool clean;
    FILE *f=tmpfile();assert(f);
    assert(!report_tail(f,out,sizeof out,&clean));
    fputs("=== RockMan3DS v1.5.4 r16 ===\nUpdate result=2 network=4 detail=-9984 revision=0\nMC open fd=10 path=secret.dat\n"
          "FRAME 320 [st=3 ar=5 sc=2]: 29.9fps mem=123KB snd(xa=1 ur=2)\n"
          "OVL activate r3_st03 (stage=3 area=5): secret\n"
          "ERR: missing CD file sdmc:/secret\n",f);
    assert(report_tail(f,out,sizeof out,&clean) && !clean);
    assert(!strstr(out,"secret") && !strstr(out,"sdmc:") && strstr(out,"network 4 detail -9984"));
    assert(strstr(out,"Session v1.5.4 r16") && strstr(out,"Frame 320 stage 3/5") &&
           strstr(out,"Load stage 3/5") && strstr(out,"Error disc") && strstr(out,"underruns 2"));
    fseek(f,0,SEEK_END);
    for(int i=0;i<1000;i++)fprintf(f,"FRAME %u [st=1 ar=2 sc=3]: 30.0fps\n",i);
    fputs(CLEAN_END "\n",f);
    assert(report_tail(f,out,240,&clean) && clean);
    assert(strlen(out)<240 && !strncmp(out,"Frame ",6) && strstr(out,"Frame 999 "));
    fclose(f);
}
''')
print('PASS previous-session diagnostic filtering, interruption marker and bounded log tails')

# The two bystanders and three departing police/Roll slots leave only 11 of
# 16 slots for 12 actors. Exercise the actual port rewrite with a stub pool.
import runpy
wagon_patch = runpy.run_path(str(ROOT/'tools/cc_decomp.py'))['guard_downtown_wagon']
run(wagon_patch(r'''
typedef struct { int rotation; } Driver;
typedef struct { int flags_0; Driver *part_44; } ST05_WAGON_CTL;
typedef struct { int routine_0; ST05_WAGON_CTL ctl; int rotation; } ST05_WAGON;
typedef struct { Driver *value_36C; } ST05_OBJ;
static Driver slot;
static int available, calls, updates, frees;
static Driver *func_80031418(void){calls++;return available?&slot:NULL;}
static void func_80031824(Driver *p){assert(p);frees++;}
static void init(ST05_WAGON *wp);
static void (*D_80131380[])(ST05_WAGON*)={init};
void func_80111898(ST05_WAGON *wp)
{
    if (wp->routine_0 == 0)
    {
        D_80131380[0](wp);
    }
    assert(wp->ctl.part_44 && wp->ctl.part_44->rotation==99);
    updates++;
}
static void init(ST05_WAGON *wp){
    ST05_WAGON_CTL *ctl=&wp->ctl;
    wp->routine_0=5;
    ctl->flags_0=0xB2;
    ctl->part_44 = func_80031418();
    if (ctl->part_44 != NULL)
    {
        ctl->part_44->rotation = wp->rotation;
    }
}
static void cleanup(ST05_OBJ *wp){
    func_80031824(wp->value_36C);
}
int main(void){
    ST05_WAGON w={0}; ST05_OBJ child={0};
    w.rotation=99;
    func_80111898(&w);func_80111898(&w);
    assert(calls==2 && updates==0);
    cleanup(&child);assert(!frees);
    available=1;func_80111898(&w);func_80111898(&w);
    assert(calls==3 && updates==2);
    child.value_36C=w.ctl.part_44;cleanup(&child);assert(frees==1);
    return 0;
}
'''))
print('PASS Downtown scene 14 driver allocation retry and null-safe cleanup')

if args.build:
    def spawn_block(unit, first, last):
        path = args.build / ('obj_' + unit[:7]) / (unit + '.raw.o.i')
        code = path.read_text()
        a = code.index(first)
        return code[a:code.index(last, a)] + '\n'

    # Execute generated C, including the quest's deferred rollback, with
    # every subset of the independent actors unavailable.
    run('''
typedef struct Actor {
    int position,value_C4,flags,routine_4,value_3;
    struct {struct Actor *part;} u_B8;
} Actor;
static Actor pool[4],room,*wp=&room;
static int mask,calls,frees,commits;
static int D_8010C9DC[4],D_8013232C[2],D_80106144[1],*D_80124434[2];
static Actor *func_8001EB98(int *unused){
    int i=calls++;assert(i<4);
    return (mask&(1<<i))?&pool[i]:NULL;
}
#define Scene_obj_ent_open func_8001EB98
static void Close_SHL_WORK(Actor *a){assert(a==pool);frees++;}
static void market(void){
    Actor *lead,*ep;
''' + spawn_block('r3_st04','lead = func_8001EB98(&D_8010C9DC[0]);','wp->routine_4 = 10;') + '''
}
static int pair(void){
    Actor *obj;
''' + spawn_block('r3_st05_5E2C','obj = func_8001EB98(&D_8013232C[0]);','stcom36_func_0028(0x17);') + '''
    commits++;return 1;
}
static void city(void){
    Actor *obj;
    for(int i=0;i<2;i++){do{
''' + spawn_block('r3_st06_6618','obj = Scene_obj_ent_open(D_80124434[i]);','Player_work.routine_0 = 3;') + '''
}
static int stage_f(void){
    Actor *slot;
''' + spawn_block('r3_st0f','slot = func_8001EB98(D_80106144);','if (Sce_flag_test(0x212)') + '''
    slot->value_3=2;return 1;
}
int main(void){
    for(mask=0;mask<16;mask++){
        memset(pool,0,sizeof(pool));pool[0].position=77;
        calls=0;market();assert(calls==4);
        for(int i=1;i<3;i++)assert(pool[i].value_C4==((mask&1 && mask&(1<<i))?77:0));
        calls=frees=commits=0;pair();
        assert(frees==((mask&3)==1) && commits==((mask&3)==3));
        calls=0;pool[0].flags=pool[1].flags=33;city();
        for(int i=0;i<2;i++)assert(pool[i].flags==((mask&(1<<i))?1:33));
    }
    calls=mask=0;stage_f();assert(!room.routine_4);
    calls=0;mask=1;stage_f();assert(room.routine_4==1 && pool[0].value_3==2);
}
''')
    print('PASS compiled ST04 followers, ST05 shell pair rollback, ST06 actors and ST0F retry')

    run('''
typedef unsigned char uint8;
typedef unsigned short uint16;
static _Alignas(2) uint8 g_psx_scratchpad[4];
typedef struct Obj {
    int position,position_fixed,work_3;
    struct {int y;} rotation;
    struct {struct {int integer;} words;} value_44;
    struct {int position;} sprite;
    struct {struct Obj *part;} u_B8;
} Obj;
static Obj slots[4],parent,part;
static int mask,calls,D_80132354[3],moved;
static Obj *func_8001EB98(int *rec){
    int i=calls++;assert(i<4);
    return mask&(1<<i)?&slots[i]:NULL;
}
static void Obj_pos_set(Obj *obj,int x,int y,int z){assert(obj==slots+3);moved++;}
static void impact(Obj *wp){
    Obj *obj,*mark;
''' + spawn_block('r3_st05_24E28','obj = func_8001EB98(&D_80132354[0]);','fx = func_80031618();') + '''
}
int main(void){
    parent.position=11;parent.u_B8.part=&part;part.position=22;
    for(mask=0;mask<16;mask++){
        memset(slots,0,sizeof(slots));calls=moved=0;impact(&parent);
        assert(calls==4 && moved==!!(mask&8));
        assert(slots[0].position==(mask&1?11:0) && slots[1].position==(mask&2?11:0));
        assert(slots[2].sprite.position==(mask&4?11:0) && slots[3].position==(mask&8?22:0));
    }
}
''')
    print('PASS compiled ST05 impact effects across all 16 allocation masks')
    run('''
typedef struct {struct {int work_1;} b;} Work;
typedef struct {Work u_C;} Part;
typedef struct {int routine_0,work_id;struct {Part *part_34;} ctl;} Walker;
static Part child;
static int ready,ticks;
static void init(Walker *wp){
    wp->routine_0=5;
    wp->ctl.part_34=ready?&child:NULL;
    if(ready){
        Part *dummy=&child;
        struct {Part *part_34;} holder={dummy},*ctl=&holder;
''' + spawn_block('r3_st05_11898','ctl->part_34->u_C.b.work_1 = wp->work_id;', 'wp->rotation.x = 0;') + '''
}
static void (*D_801313DC[])(Walker*)={init};
static void tick(Walker *wp){
    if(!wp->routine_0){
''' + spawn_block('r3_st05_11898','D_801313DC[0](wp);','wp->anim_prev_AD = wp->anim_AC;') + '''
    assert(wp->ctl.part_34->u_C.b.work_1==42);ticks++;
}
typedef unsigned char uint8;
static uint8 g_psx_scratchpad[2];
static int D_801380A0[3],D_801380B8[3],D_80138078,D_80138020=1;
static int team_ready(void){
''' + spawn_block('r3_st05_13E6C','if (D_801380A0[0] &&','if (D_80138080 != 0)') + '''
        return 1;
    }
    return 0;
}
int main(void){
    Walker w={.work_id=42};tick(&w);tick(&w);assert(!w.routine_0 && !ticks);
    ready=1;tick(&w);tick(&w);assert(w.routine_0==5 && ticks==2);
    for(int mask=0;mask<64;mask++){
        for(int i=0;i<3;i++){D_801380A0[i]=mask&(1<<i);D_801380B8[i]=mask&(8<<i);}
        assert(team_ready()==(mask==63));
    }
}
''')
    print('PASS compiled Downtown walker retry and all 64 team combinations')

# Run the console DNS lifetime code with a stalled OS lookup. No traffic.
run('''
#include <netdb.h>
#include <netinet/in.h>
enum { NET_OK, NET_SERVICE, NET_DNS, NET_CANCEL };
typedef void *Thread;
typedef struct {int (*cancelled)(void);uint64_t end;} Transfer;
static int net_detail,finished,joins,freed,exits,cancel;
static int cancelled(void){return cancel;}
static uint64_t now_ms(void){return 1;}
#define R_FAILED(x) ((x)<0)
#define R_SUCCEEDED(x) ((x)>=0)
#define threadCreate(...) ((void*)1)
static int threadJoin(Thread id,uint64_t ns){assert(id);joins++;return finished?0:-1;}
static void threadFree(Thread id){assert(finished);freed++;}
static void socExit(void){assert(finished);exits++;}
''' + section('update_http.c','/* SOC DNS calls','#endif\n\nstatic int fetch') + '''
int main(void){
    Transfer t={cancelled,5000};
    assert(lookup(&t,"a")==NET_DNS && joins==200 && dns.thread);
    dns.pool=malloc(16);assert(!reap_dns() && !exits && !freed);
    assert(lookup(&t,"b")==NET_DNS && !strcmp(dns.host,"a"));
    finished=1;assert(reap_dns() && exits==1 && freed==1);
    cancel=1;finished=0;
    assert(lookup(&t,"a")==NET_CANCEL && dns.thread && !reap_dns());
    finished=1;assert(reap_dns() && exits==2 && freed==2);
    cancel=0;assert(lookup(&t,"c")==NET_DNS && !dns.thread && freed==3);
}
''')
print('PASS stalled DNS timeout, cancellation, deferred SOC cleanup and retry')

if args.build:
    run('''
typedef int sint16;
typedef int sint32;
typedef struct { struct {int pad;} position_fixed_prev; } STAGE_OBJ;
typedef struct { int be_flag,id,type,work_0,timer,frame,x_1C,y_1E,z_20,routine_1,flags; } STAGE_FX;
typedef struct { STAGE_OBJ *child_28,*child_60,*child_30; STAGE_FX *fx_64; int tbl_A4; } ST00_ROOM_FX;
typedef struct {int frame_10;} STAGE_ROOM;
static int D_800BC7F0,D_8011AF4C,D_8011AE0C[16],D_8011B377[16],D_80122428,D_8011B2E8=9;
static int D_800BBB38,D_800BBC18,mask,actors,effects,models;
static STAGE_OBJ group[16];
static STAGE_FX fx[4];
#define func_8001E6C0(...) ((void)0)
static void Model_work_init(STAGE_OBJ *o,int *p){assert(o);models++;}
static STAGE_OBJ *Scene_obj_ent_open(int *e){
    int i=actors++;return mask&(1<<i)?group+i:NULL;
}
static STAGE_FX *func_80031618(void){
    int i=effects++;assert(i<4);return mask&(1<<i)?fx+i:NULL;
}
''' + stage_body('00','r3_st00','func_80100EFC') + stage_body('07','r3_st07','func_8010086C') + '''
int main(void){
    for(mask=0;mask<65536;mask++){
        ST00_ROOM_FX room={.child_28=mask&2?group+1:NULL,.child_60=mask&32768?group+15:NULL,
                          .child_30=mask&8?group+3:NULL};
        actors=models=effects=0;func_80100EFC(&room);
        assert(actors==16 && models==__builtin_popcount(mask&65534));
        assert(room.tbl_A4==9 && !!room.fx_64==(mask&1));
    }
    for(mask=0;mask<16;mask++){
        STAGE_ROOM room={0x82};effects=0;memset(fx,0,sizeof(fx));
        func_8010086C(&room);assert(effects==4);
        for(int i=0;i<4;i++)assert(fx[i].flags==((mask&(1<<i))?32:0));
    }
}
''')
    print('PASS compiled tutorial 65536 actor masks and ST07 four-effect loop')
    emitters = [stage_body(stage,'stcom35','stcom35_func_006C') for stage in ('00','0b','0c','12','19')]
    assert len(set(emitters))==1
    run('''
typedef struct {
    int be_flag,id,type,work_0,work_1,timer,routine_3;
    struct {int pos_8[3],mode_0,value_E,value_F,value_10;struct {int word;} color_4;} sprite;
} STCOM_EFFECT;
static int calls,closed;
static STCOM_EFFECT *func_80031618(void){calls++;return NULL;}
static void func_80031988(STCOM_EFFECT *p){assert(p);closed++;}
''' + emitters[0] + '''
int main(void){
    STCOM_EFFECT parent={0};
    for(int i=0;i<17;i++)stcom35_func_006C(&parent);
    assert(calls==2 && closed==1 && parent.routine_3==17);
}
''')
    print('PASS shared emitter expiry with a full effect pool across five overlays')

# Exhaust ordinary geometry, batch and texture storage, then render Moji
# glyphs. Use production allocation, packing and clipping code with GPU stubs.
run(section(gpu,'#define MAX_PSX_VERTS','typedef struct {\n    uint32_t key;') + '''
typedef struct {int inited;struct {void *data;} tex;} TexCacheEntry;
static TexCacheEntry g_tex_cache[TEX_CACHE_SLOTS+1];
#define C3D_SetScissor(...) ((void)0)
static uint16_t g_vram[512][1024], atlas[65536];
static unsigned g_window, g_frame_count, g_vert_capacity=MAX_PSX_VERTS;
static unsigned g_vbo_idx, g_vbo_cap[2], g_batch_capacity=MAX_PSX_BATCHES;
static PsxVert verts[MAX_PSX_VERTS], *g_vbo=verts, *g_vbo_buf[2];
static DrawBatch g_initial_batches[MAX_PSX_BATCHES], *g_batches=g_initial_batches;
static int waits,allocs;
#define ensure_frame_began() (++waits)
#define linearSpaceFree() 0u
#define linearAlloc(n) NULL
#define linearFree(p) ((void)0)
#define malloc(n) (++allocs,(void*)0)
''' + section(gpu,'static uint8_t g_morton8','bool psx_gpu_init_3ds') +
    section(gpu,'static inline int window_coord','static volatile VSYNC_FUNC') +
    section(gpu,'static inline uint16_t opaque_texel','static void decode_vram_page') +
    section(gpu,'/* --- Batch Builder ---','static inline PsxVert make_v(') + '''
static unsigned sample(int u,int v) {
    return atlas[((v>>3)*32+(u>>3))*64+g_morton8[v&7][u&7]];
}
int main(void) {
    init_morton_table();
    assert(is_font_sprite(31,12,12) && !is_font_sprite(31,16,16) && !is_font_sprite(30,12,12));
    int u=0,v=0;
    assert(rescue_sprite(31,0,0,12,12,&u,&v)<0 && !waits);
    g_tex_cache[TEX_CACHE_SLOTS]=(TexCacheEntry){1,{atlas}};
    assert(rescue_sprite(31,0,1,12,12,&u,&v)<0);
    assert(rescue_sprite(31,0,0,17,12,&u,&v)<0);
    draw_class=DRAW_UI;
    for(int i=0;i<64;i++){
        u=v=0;
        assert(rescue_sprite(0,0,0,8,8,&u,&v)==128);
    }
    assert(rescue_sprite(0,0,0,8,8,&u,&v)<0);
    draw_class=DRAW_FONT;
    for(int i=0;i<192;i++){
        int code=i%132;
        u=code%21*12; v=code/21*12;
        g_vram[42][32+3]=i+1;
        for(int y=0;y<12;y++)for(int x=0;x<3;x++)g_vram[256+v+y][960+u/4+x]=0x3030;
        assert(rescue_sprite(31,42*64+2,0,12,12,&u,&v)==128);
        assert(u==(i%16)*16 && v==64+(i/16)*16);
    }
    assert(waits==256 && rescue_sprite(31,0,0,12,12,&u,&v)<0);
    for(int i=0;i<192;i++)for(int y=0;y<12;y++)for(int x=0;x<12;x++)
        assert(sample((i%16)*16+x,64+(i/16)*16+y)==((x&1)?opaque_texel(i+1):0));
    memset(&drops,0,sizeof(drops));
    draw_class=DRAW_WORLD;
    g_cur_verts=g_vert_capacity-384*6;
    assert(!ensure_vbo_room(3) && drops.vertices==1);
    g_cur_batches=g_batch_capacity-384;
    assert(!acquire_batch(6,1,0,0,0,1) && !acquire_batch(6,1,0,0,0,1));
    assert(allocs==1 && drops.batches==2);
    PsxVert p={0};
    for(int i=0;i<384;i++){
        draw_class=i<192?DRAW_UI:DRAW_FONT;
        emit_quad(&p,&p,&p,&p,i%2,0,0,0,1);
    }
    assert(g_cur_verts==g_vert_capacity && g_cur_batches==g_batch_capacity);
    assert(!ensure_vbo_room(6) && !acquire_batch(6,0,0,0,0,1));
    for(int wide=0;wide<2;wide++)for(int page=0;page<=256;page+=256){
        int r=320,b=240;
        set_clip_corner(0xe3000000u|80|((page+24)<<10),0,page,wide,&r,&b);
        set_clip_corner(0xe4000000u|239|((page+76)<<10),0,page,wide,&r,&b);
        assert(g_clip_x==80 && g_clip_y==24 && g_clip_w==160 && g_clip_h==53);
    }
    assert(min_ot_words_for_cmd(0x64)==4 && min_ot_words_for_cmd(0x7c)==3);
}
''')
print('PASS dialogue palette snapshots, 256 fallback cells, reserved vertices and batches, both pages and aspect ratios')

run(section(gpu,'static inline uint32_t rgb8_clear','void DrawOTag') + '''
int main(void) {
    assert(rgb8_clear(0,0,0)==0);
    assert(rgb8_clear(255,0,0)==0xff0000);
    assert(rgb8_clear(0,255,0)==0x00ff00);
    assert(rgb8_clear(0,0,255)==0x0000ff);
    assert(rgb8_clear(6,13,32)==0x060d20);
}
''')
print('PASS RGB8 cutscene backdrop and channel order')

run('''
typedef unsigned char u_char;
typedef void (*CdlCB)(u_char,u_char *);
enum {CdlStatStandby=2,CdlStatRead=32,CdlComplete=2};
''' + section(cd,'static CdlCB g_sync_cb','static int32_t g_cur_lba') +
section(cd,'static u_char cd_drive_status','/* Missing Compact') + '''
static int calls;
static void done(u_char code,u_char *data) {
    assert(code==CdlComplete && data[0]==2);
    calls++;
    assert(CdSync(1,NULL)==CdlComplete);
    data[0]=99;
    if(calls==1) g_sync_pending=1;
}
int main(void) {
    u_char r=0;
    g_reading=1;
    assert(CdSync(1,&r)==CdlComplete && r==34);
    g_reading=0;
    g_xa_playing=1;
    assert(CdSync(0,&r)==CdlComplete && r==34);
    g_xa_playing=0;
    g_sync_res[0]=2;
    g_sync_pending=1;
    g_sync_cb=done;
    assert(!CdSync(1,&r) && r==2 && calls==1);
    assert(CdSync(1,&r)==2 && calls==2);
    cd_finish_sync();
    assert(calls==2 && g_sync_res[0]==2);
    g_sync_pending=1;
    cd_finish_sync();
    assert(CdSync(0,NULL)==2 && calls==3);
}
''')
print('PASS CD data and XA status, polling, reentrant completion and callback delivery once')

run((ROOT / 'shim_include/map_visibility.h').read_text() + '''
int main(void) {
    /* A long strip crosses the viewport with all sampled points offscreen. */
    for (int wide = 0; wide <= 1; ++wide) {
        assert(map_triangle_visible(-980,30,400,50,400,60,wide));
        assert(map_triangle_visible(400,60,400,50,-980,30,wide));
        assert(map_triangle_visible(160,-900,-900,800,1000,800,wide));
        assert(!map_triangle_visible(-150,10,10,-150,-150,-150,wide));
        assert(!map_triangle_visible(80,240,110,333,100,260,wide));
        assert(!map_triangle_visible(-400,50,400,50,50,50,wide));
    }
    assert(map_triangle_visible(-41,30,-10,60,-10,80,1));
    assert(!map_triangle_visible(-41,30,-10,60,-10,80,0));
    assert(map_triangle_visible(359,100,420,100,420,180,1));
    assert(!map_triangle_visible(359,100,420,100,420,180,0));
    assert(!map_triangle_visible(360,100,420,100,420,180,1));
}
''')
if args.build:
    view = (args.build / 'obj_decomp/code_8001F828.o.i').read_text()
    assert view.count('g_3ds_widescreen ? 0x140 : 0x100') == 2
    assert view.count('g_3ds_widescreen ? 134 : 106') == 1
    assert view.count('!map_triangle_visible(') == 6
print('PASS map edges, crossing triangles and 4:3 / widescreen visibility')

run('''
enum { NDSP_SEQ_FIRST=0, NDSP_SEQ_COUNT=3, NDSP_WBUF_QUEUED=1, NDSP_WBUF_PLAYING=2 };
typedef struct { struct { int status; } bufs[2]; int active, released; uint32_t age; } NdspVoiceState;
static NdspVoiceState g_voices[3];
static uint32_t g_voice_clock=4;
''' + section(snd,'static int voice_pending','static void seq_note_on') + '''
int main(void){
    for(int i=0;i<3;i++){
        assert(alloc_seq_ndsp_chn()==i);
        g_voices[i].active=1;
        g_voices[i].age=i+1;
        g_voices[i].bufs[i%2].status=NDSP_WBUF_QUEUED;
    }
    assert(alloc_seq_ndsp_chn()==0);
    g_voices[2].released=1;
    assert(alloc_seq_ndsp_chn()==2);
    g_voices[1].released=1;
    assert(alloc_seq_ndsp_chn()==1);
    g_voices[2].age=UINT32_MAX;
    assert(alloc_seq_ndsp_chn()==2);
    g_voices[0].bufs[0].status=NDSP_WBUF_PLAYING;
    assert(voice_pending(g_voices));
    g_voices[0].bufs[0].status=3;
    assert(alloc_seq_ndsp_chn()==0);
}
''')
print('PASS queued attacks, loop handoff, release priority and wrapped voice ages')

run('''
typedef struct { int16_t x,y,w,h; } RECT;
typedef unsigned long u_long;
static uint16_t g_vram[512][1024];
static uint32_t g_page_gen[2][16], g_clut_gen[512][64], g_vram_gen;
static int g_last_tex_slot, g_psx_in_interp_frame, g_load_images;
#define notify_tex_cache_dirty_pages(...) ((void)0)
''' + section(gpu,'static void mark_vram_rect_dirty','int ClearImage') +
    section(gpu,'int LoadImage','int MoveImage') +
    section(gpu,'static uint32_t compute_page_gen','static void update_tex_alpha_flags') + '''
int main(void) {
    u_long data[1024]={0}, result[1024]={0};
    memset(data,0x44,sizeof data);
    RECT r={1,511,1024,2};
    LoadImage(&r,data);
    StoreImage(&r,result);
    assert(!memcmp(data,result,4096));
    for(int i=0;i<16;i++)assert(g_page_gen[0][i] && g_page_gen[1][i]);
    for(int i=0;i<64;i++)assert(g_clut_gen[511][i] && g_clut_gen[0][i]);
    uint32_t p=compute_page_gen(0x18f), c=compute_clut_gen(1,63);
    mark_vram_rect_dirty(1,511,1024,2);
    assert(compute_page_gen(0x18f)!=p && compute_clut_gen(1,63)!=c);
    uint32_t gen=g_vram_gen;
    r.w=1025; LoadImage(&r,data); StoreImage(&r,result);
    r.w=1; r.h=513; LoadImage(&r,data); StoreImage(&r,result);
    assert(gen==g_vram_gen);
}
''')
print('PASS wrapped VRAM texture pages, palette updates and invalid transfer bounds')

run('''
typedef enum { APTHOOK_ONSUSPEND, APTHOOK_ONSLEEP, APTHOOK_ONRESTORE, APTHOOK_ONWAKEUP } APT_HookType;
static int g_3ds_quit_requested, sleeping, paused, cd, resumes, closed, invalidations;
static bool aptMainLoop(void){return !closed;}
static void psx_interp60_reset(void){}
static void psx_ui_cancel_update(void){}
static void psx_ui_restore_light(void){}
static void psx_botui_invalidate(void){++invalidations;}
static void psx_snd_set_paused(int state){
    if(!state){assert(!sleeping);++resumes;}
    paused=state;
}
static void psx_cd_set_paused(int state){cd=state;}
''' + section('main_3ds.c','static unsigned suspended;', 'static int fatal_exit;') + '''
int main(void){
    for(int i=0;i<50;i++){
        on_apt_hook(APTHOOK_ONSUSPEND,NULL);
        sleeping=1;
        on_apt_hook(APTHOOK_ONSLEEP,NULL);
        on_apt_hook(APTHOOK_ONWAKEUP,NULL);
        assert(psx_app_pump() && paused && cd);
        on_apt_hook(APTHOOK_ONRESTORE,NULL);
        assert(paused && cd);
        sleeping=0;
        assert(psx_app_pump() && !paused && !cd);
    }
    assert(resumes==50 && invalidations==50);
    on_apt_hook(APTHOOK_ONSUSPEND,NULL);
    on_apt_hook(APTHOOK_ONRESTORE,NULL);
    closed=1;
    assert(!psx_app_pump() && paused && cd);
    closed=0;
    g_3ds_quit_requested=1;
    assert(!psx_app_pump() && resumes==50);
}
''')
print('PASS 50 nested HOME/lid cycles, deferred audio resume and close during suspension')
