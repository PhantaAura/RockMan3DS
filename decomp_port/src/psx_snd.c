#include "psx_mem.h"
#include "psyq/libsnd.h"
#include "psyq/libspu.h"
#include <string.h>

/* Milestone 1/2 silent audio shims with exact VAB transfer byte tracking so
 * cd_cmd_read_comb's CD_COMB_VAB state machine never desyncs on DEMO_DAT / stage VABs. */
static short g_next_seq = 0;

#define MAX_VAB_SLOTS 16
static uint32_t g_vab_rem_bytes[MAX_VAB_SLOTS];

void SsInit(void) { memset(g_vab_rem_bytes, 0, sizeof(g_vab_rem_bytes)); }
void SsQuit(void) {}
void SsStart(void) {}
void SsSetTableSize(char *table, short s_max, short t_max) { (void)table; (void)s_max; (void)t_max; }
void SsSetTickMode(long tick_mode) { (void)tick_mode; }
void SsSetMVol(short voll, short volr) { (void)voll; (void)volr; }
void SsSetRVol(short voll, short volr) { (void)voll; (void)volr; }
char SsSetReservedVoice(char voices) { return voices; }
short SsUtSetReverbType(short type) { return type; }
void SsUtSetReverbDepth(short ldepth, short rdepth) { (void)ldepth; (void)rdepth; }
void SsUtReverbOn(void) {}
void SsSetMono(void) {}
void SsSetStereo(void) {}
void SsSetSerialAttr(char s_num, char attr, char mode) { (void)s_num; (void)attr; (void)mode; }
void SsSetSerialVol(char s_num, short voll, short volr) { (void)s_num; (void)voll; (void)volr; }

short SsSeqOpen(u_long *addr, short vab_id) { (void)addr; (void)vab_id; return g_next_seq++ & 7; }
void SsSeqPlay(short seq_access_num, char play_mode, short l_count) { (void)seq_access_num; (void)play_mode; (void)l_count; }
void SsSeqStop(short seq_access_num) { (void)seq_access_num; }
void SsSeqClose(short seq_access_num) { (void)seq_access_num; }
void SsSeqSetVol(short seq_access_num, short voll, short volr) { (void)seq_access_num; (void)voll; (void)volr; }

short SsSepOpen(u_long *addr, short vab_id, short seq_num) { (void)addr; (void)vab_id; (void)seq_num; return g_next_seq++ & 7; }
void SsSepPlay(short sep_access_num, short seq_num, char play_mode, short l_count) { (void)sep_access_num; (void)seq_num; (void)play_mode; (void)l_count; }
void SsSepStop(short sep_access_num, short seq_num) { (void)sep_access_num; (void)seq_num; }
void SsSepClose(short sep_access_num) { (void)sep_access_num; }
void SsSepSetVol(short sep_access_num, short seq_num, short voll, short volr) { (void)sep_access_num; (void)seq_num; (void)voll; (void)volr; }
short SsIsEos(short access_num, short seq_num) { (void)access_num; (void)seq_num; return 1; }

short SsVabOpenHeadSticky(u_char *addr, short vabid, u_long sbaddr) {
    (void)sbaddr;
    short id = (vabid >= 0 && vabid < MAX_VAB_SLOTS) ? vabid : 0;
    uint32_t vb_size = 0;
    if (addr) {
        VabHdr hdr;
        memcpy(&hdr, addr, sizeof(hdr));
        uint32_t vh_size = 0x20u + 128u * 16u + (uint32_t)hdr.ps * 16u * 32u + 256u * 2u;
        if (hdr.fsize > vh_size) {
            vb_size = (uint32_t)(hdr.fsize - vh_size);
        }
    }
    g_vab_rem_bytes[id] = vb_size;
    psx_logf("VAB open slot=%d vb_size=%u B", (int)id, (unsigned)vb_size);
    return id;
}

short SsVabTransBodyPartly(u_char *addr, u_long bufsize, short vabid) {
    (void)addr;
    short id = (vabid >= 0 && vabid < MAX_VAB_SLOTS) ? vabid : 0;
    if (g_vab_rem_bytes[id] > bufsize) {
        g_vab_rem_bytes[id] -= (uint32_t)bufsize;
        return -2; /* PsyQ: still transferring, send next sector */
    }
    g_vab_rem_bytes[id] = 0;
    return id; /* PsyQ: VAB body transfer complete */
}

short SsVabTransCompleted(short immediateFlag) { (void)immediateFlag; return 1; }
void SsVabClose(short vab_id) {
    if (vab_id >= 0 && vab_id < MAX_VAB_SLOTS) g_vab_rem_bytes[vab_id] = 0;
}

short SsUtKeyOffV(short voice) { (void)voice; return 0; }
void SsUtAllKeyOff(short mode) { (void)mode; }
long SsUtGetVagAddr(short vabId, short vagId) { (void)vabId; (void)vagId; return 0x1010; }

void SpuInit(void) {}
void SpuQuit(void) {}
void SpuSetEnv(SpuEnv *env) { (void)env; }
long SpuGetKeyStatus(u_long voice_bit) { (void)voice_bit; return 0; }
void SpuSetKeyOnWithAttr(SpuVoiceAttr *attr) { (void)attr; }
void SpuSetKey(long on_off, u_long voice_bit) { (void)on_off; (void)voice_bit; }
