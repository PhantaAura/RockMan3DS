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
#define XA_RING_SLOTS 8
#define XA_PCM_SAMPLES_MAX 4032
#define NDSP_WBUF_QUEUED 1
#define NDSP_WBUF_PLAYING 2
static int g_xa_active=1,g_xa_paused,g_xa_fp=1,g_ndsp_ready=1,g_xa_eof,g_xa_write_idx;
static int g_xa_rate,g_xa_stereo=-1,g_xa_stride=32,g_xa_next_lba,g_xa_cur_lba,g_xa_end_lba=70;
static int g_xa_rbuf_pos,g_xa_file_no=1,g_xa_chan_no,g_xa_had_audio,g_stat_xa_secs;
static int32_t g_xa_prev[2][2];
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
    assert(frames*(1+st)<=4032 && frames*150==span*rt);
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
}
''')
print('PASS XA gain, gaps, mono/stereo frames, format retry, EOF')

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
