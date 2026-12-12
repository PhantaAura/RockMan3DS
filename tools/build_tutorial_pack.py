#!/usr/bin/env python3
"""Build the native Legends3DS tutorial asset pack from a user-owned extracted MML USA DAT directory.

This is an offline cooker. It does not download or redistribute Capcom data. The generated RomFS output
is for the owner of the source disc and MUST NOT be bundled in source releases.
"""
from __future__ import annotations
import argparse, ctypes, hashlib, json, os, struct, subprocess, tempfile, sys
from dataclasses import dataclass
from pathlib import Path
from mml_pipeline import known_negative_material_overlay, known_stage_negative_overlay, NEGATIVE_OVERLAY_SHA256, OPTIONAL_LOADS
from cook_actor_combat import OwnerExe, build_metadata
import cook_intro_bg
from cook_source_fade import cook as cook_source_fade
from cook_source_event_phase5 import cook as cook_source_event_phase5
from cook_source_event_phase6 import cook as cook_source_event_phase6
from cook_source_event_poll import cook as cook_source_event_poll
from cook_source_event_phase2 import cook as cook_source_event_phase2
from cook_source_event_command import cook as cook_source_event_command
from cook_source_prop_lift import cook as cook_source_prop_lift
from cook_source_effect_dispatch import cook as cook_source_effect_dispatch
from cook_source_palette_c0 import cook as cook_source_palette_c0
from source_player_head import select_fresh_player_head
from cook_source_scene_view import cook as cook_source_scene_view
from cook_hit_proxy import build_metadata as cook_hit_proxy_rules
from cook_class60_06 import cook_from_dat as cook_class60_06
from cook_reaction_profile import cook as cook_reaction_profile
from cook_actor_angle import cook as cook_actor_angle
from source_player_arms import select_player_meshes

SECTOR=0x800
SOURCE_ROOT=Path(__file__).resolve().parents[1]
CORE_CONTAINERS=("ST00.BIN","ST00_00.BIN","ST00_01.BIN","ST00_02.BIN","ST00_03.BIN","ST00_04.BIN",
                 "INIT_DAT.BIN","HEAD01.BIN","ARM00R.BIN","ARM00L.BIN","LEG00.BIN")
TYPE0_WANTED={
 r"..\MAP\DATA\ST00_MAP.IDX":"stage/ST00_MAP.IDX",
 r"..\MAP\DATA\ST00_MAP.MDT":"stage/ST00_MAP.MDT",
 r"..\SCR\DATA\ST00.STG":"stage/ST00.STG",
 r"..\SCR\DATA\ST00.HED":"stage/ST00.HED",
 r"..\PROGBIN\R3_ST00.BIN":"stage/R3_ST00.BIN",
 r"..\PLBIN\PL00B00P.PBD":"player/PL00B00P.PBD",
 r"..\PLBIN\PL00H01P.PBD":"player/PL00H01P.PBD",
 r"..\PLBIN\PL00R00P.PBD":"player/PL00R00P.PBD",
 r"..\PLBIN\PL00L00P.PBD":"player/PL00L00P.PBD",
 # Buster left arm, resident from INIT_DAT; 0x8002786C set 2 draws it.
 r"..\PLBIN\PL00L04P.PBD":"player/PL00L04P.PBD",
 # Its keys/poses (0x800321C8 / 0x800329D4 use PL00L04S/M when +0x171 != 0).
 r"..\PLBIN\PL00L04S.PBD":"player/PL00L04S.PBD",
 r"..\PLBIN\PL00L04M.PBD":"player/PL00L04M.PBD",
 r"..\PLBIN\PL00F00P.PBD":"player/PL00F00P.PBD",
 r"..\PLBIN\PL00M00S.PBD":"player/PL00M00S.PBD",
 r"..\PLBIN\PL00M00M.PBD":"player/PL00M00M.PBD",
 r"..\PLBIN\PL00R00S.PBD":"player/PL00R00S.PBD",
 r"..\PLBIN\PL00R00M.PBD":"player/PL00R00M.PBD",
 r"..\PLBIN\PL00L00S.PBD":"player/PL00L00S.PBD",
 r"..\PLBIN\PL00L00M.PBD":"player/PL00L00M.PBD",
 r"..\mess\st00_01.msg":"messages/st00_01.msg",
 r"..\mess\st00_02.msg":"messages/st00_02.msg",
}
TYPE0_OPTIONAL={r"..\SCR\DATA\ST00.HD2":"stage/ST00.HD2"}

# Stages beyond ST00, one entry each. The stage container holds the overlay and
# map quartet (canonical loads, as tools/build_stage_catalog.py checks); each
# area container holds that area's EBD and pages. Area i of the stage is
# areas[i]; ebd names the EBD each area container carries. The flow tables
# come from l3cook_st00_flow --stage N (addresses in src/flow/st00_flow.cpp).
# Output: legends3ds/tutorial/stages/stNN/ (map.l3map, render.l3render,
# init.l3init, flow.l3flow, ebd/area_NN.l3ebd, materials/*area_NN.l3mc).
EXTRA_STAGES={
    # Area 3 has no ST02_03.BIN; the stage container (which carries the same
    # EBD and the area-0 pages) stands in for it (CANDIDATE).
    2:{'container':'ST02.BIN','areas':('ST02_00.BIN','ST02_01.BIN','ST02_02.BIN','ST02.BIN'),
       'ebd':r'..\EMBIN\ST02_01.EBD','events':(4,),
       # 40/06's prop roll tables (0x80103D8C reads them by key).
       'event_extra':{4:['801079E4:198']}},
    # ST03: areas 0, 1 and 2 (the open field) all run on ST03_00.BIN
    # (ST03_00A.EBD, st03_00.msg) with ST03.BIN's map quartet: 4 KiB at
    # 0x8016C000 equal in oracle saves m3_01 (area 1), m3_02 (area 0), m3_13
    # and m3_26 (area 2). Areas 3..8 use their own containers, not
    # identified yet (None: map data only).
    3:{'container':'ST03.BIN','areas':('ST03_00.BIN','ST03_00.BIN','ST03_00.BIN',None,None,None,None,None,None),
       'ebd':{0:r'..\EMBIN\ST03_00A.EBD',1:r'..\EMBIN\ST03_00A.EBD',2:r'..\EMBIN\ST03_00A.EBD'},'events':(8,96,97),
       # Event 8's package also carries the object set table (23 sets, 0x80116578) and every set's records
       # (0x80115384.., 0x801154B0.., 0x801158E8..), the generic NPC tables, police paths and doors.
       'event_extra':{8:['80116578:184','80115384:100','801154B0:560','801158E8:1360','80116E68:64','80116DAC:112','80116ED4:112','80117274:88','801152E4:128'],
                      # S6: event 0x60 (Roll at the car, record 0x80116754) and 0x61 (spawns 0x801167E8 / 0x801167FC).
                      96:['80116754:20']},
       # S9: event 8 scene 3 picks camera 0x8011639C (flag 22) or 0x8011630C at a branch join.
       'event_cameras':{8:['8011639C']},
       # Roll's workshop (main phase 5): SUPPORT.BIN's message file, cooked as messages/support.l3msg.
       'support_msg':'SUPPORT.BIN'},
    # Stage 4 (Apple Market, S4): area 0 the town (ST04_00.BIN; B..F are story
    # variants, CANDIDATE: 00 until checked on the oracle), areas 1..5 the shops.
    4:{'container':'ST04.BIN','areas':('ST04_00.BIN','ST04_01.BIN','ST04_02.BIN','ST04_03.BIN','ST04_04.BIN','ST04_05.BIN'),
       'ebd':{0:r'..\EMBIN\ST04_00A.EBD',1:r'..\EMBIN\ST04_01.EBD',2:r'..\EMBIN\ST04_02.EBD',3:r'..\EMBIN\ST04_03.EBD',
              4:r'..\EMBIN\ST04_04.EBD',5:r'..\EMBIN\ST04_05.EBD'},'events':(),
       # Stage init 0x8010044C: 0x8001E4C4(0x8010AF44, 0x8010AF4C + 8 * 0x800C1B62); flag 2 -> row 13, flag 70 -> row 12.
       'door_locks':(0x8010AF44,14,((2,13),(70,12))),
       # 0x80101E68's set table (58 sets) and its records, ST04's generic NPC tables.
       'stage_data':['8010C010:464','8010AFC8:4168','8010C6C0:112','8010C77C:64','8010C7E8:112',
                     # S7: the four 0x8001EB98 records of area 0's flag-70 path (the kids).
                     '8010C9DC:80'],
       # Classes whose variant 0 (1F800058 table 0x8010A570) is the generic NPC 0x8010215C.
       'generic_npc':(0x8010A570,0x8010215C)},
    # Stage 5 (Uptown, S8). Area 0 has ten story variants (ST05_00..00J); ST05_00
    # (EBD 00A) stands in until the oracle names the S8 one (CANDIDATE). Area 3
    # has no container.
    5:{'container':'ST05.BIN','areas':('ST05_00.BIN','ST05_01.BIN','ST05_02.BIN',None,'ST05_04.BIN'),
       'ebd':{0:r'..\EMBIN\ST05_00A.EBD',1:r'..\EMBIN\ST05_01a.EBD',2:r'..\EMBIN\ST05_02.EBD',4:r'..\EMBIN\ST05_04.EBD'},
       # Event 0x0C (12): Tron briefs the Servbots (handler 0x80105220); event 5 (S8d:
       # Mega Man stops the dog, handler 0x80101420).
       'events':(12,5,14,6),
       # Area 0's story variant B (ST05_00B.BIN: EBD 00B with the dog, class 0x2A, and Tron
       # behind the pole, family 0x40 class 9). The oracle saves show it once flag 2 is set
       # (m3_21 / m3_24 / m3_25); cooked as ebd/area_00b.l3ebd and materials/actor_area_00b.l3mc
       # (uploads: the base area container, then B's; CANDIDATE order).
       # Area 1's variant C (ST05_01C.BIN: EBD 01c with the mech, family 0x40 class 0, and Tron, class 9;
       # textures BS0900 / BS0901): the S11 fight after event 6 (CANDIDATE selection rule, runtime side).
       'area_variants':{0:(('b','ST05_00B.BIN',r'..\EMBIN\ST05_00B.EBD'),),
                        1:(('c','ST05_01C.BIN',r'..\EMBIN\ST05_01c.EBD'),)},
       # Stage init 0x80106B28: 0x8001E4C4(0x801309B4, 0x801309BC + 8 * 0x800C1B62); flag 1 -> row 13, flag 2 -> row 12.
       # Rows 14 (0x80130A2C: area 1's lockdown, 0x80106F00 / 0x80106F94) and 15 (0x80130A34: after
       # the fight, 0x80106FEC) are passed explicitly, so 16 rows are copied (14 left the S9/S10
       # lockdown unapplied: gap G12; checked against the oracle m3_29: row 13 then 14 = 7e1..7e6, 7e8).
       'door_locks':(0x801309B4,16,((1,13),(2,12))),
       # 0x80105C18's set table (28 sets) and records, ST05's generic NPC tables (ST03's bytes).
       'stage_data':['80130668:224','8012F464:3360','8013106C:112','80131128:64','80131194:112','80131448:920'],
       # Classes whose variant 0 (1F800058 table 0x8012D9C4) is the generic NPC 0x8010D400.
       'generic_npc':(0x8012D9C4,0x8010D400)},
    # Stage 6 (City Hall plaza, S8b). Area 0 has story variants (ST06_00..00D); ST06_00
    # (EBD 00A) stands in (CANDIDATE). Areas 1 and 4 carry ST06_02d.EBD; area 5 has no container.
    6:{'container':'ST06.BIN','areas':('ST06_00.BIN','ST06_01.BIN','ST06_02.BIN','ST06_03.BIN','ST06_04.BIN',None),
       'ebd':{0:r'..\EMBIN\ST06_00A.EBD',1:r'..\EMBIN\ST06_02d.EBD',2:r'..\EMBIN\ST06_02a.EBD',3:r'..\EMBIN\ST06_03.EBD',4:r'..\EMBIN\ST06_02d.EBD'},
       # Events 0x0D (13, the plaza: 0x80101A60) and 0x0B (11, City Hall: 0x801012CC).
       'events':(13,11,98),
       # Event 0x0B loads its camera programs from pointer table 0x80122894.
       'event_cameras':{11:['80122764','801227B0','801227FC','80122848']},
       # Stage init: 0x8001E4C4(0x801226A4, 0x801226AC + 8 * 0x800C1B62); flag 1 -> row 13, flag 2 -> row 12.
       'door_locks':(0x801226A4,14,((1,13),(2,12))),
       'stage_data':['80123194:64','801228AC:2180','80124E7C:112','80124F38:64','80124FA4:112'],
       'generic_npc':(0x80121BD8,0x80109348)},
    # Stage 0x0F (City Hall interiors, S8): area 0 police station (ST0F_00), area 2
    # the City Hall hallway (ST0F_02; story variants 02B/02C/02D stand in by the base
    # file, CANDIDATE), area 3 the bank (ST0F_03); area 1 has no container. Leaving
    # City Hall goes stage 6 area 1 -> stage 0x0F area 2 -> the plaza (oracle m3_19).
    0x0F:{'container':'ST0F.BIN','areas':('ST0F_00.BIN',None,'ST0F_02.BIN','ST0F_03.BIN'),
       'ebd':{0:r'..\EMBIN\ST0F_00.EBD',2:r'..\EMBIN\ST0F_02.EBD',3:r'..\EMBIN\ST0F_03.EBD'},'events':(),
       # Stage init 0x80100210: 0x8001E4C4(0x801058F8, 0x80105900 + 8 * 0x800C1B62), 12 rows, no flag rows.
       'door_locks':(0x801058F8,12)},
    # Stage 9 (the first ruin, S5): nine areas; the S5 scenes (oracle saves
    # m3_09..m3_11) all run in area 0 on ST09_00.BIN (4 KiB at 0x8016C000).
    # The other areas' containers are not identified yet (map data only).
    9:{'container':'ST09.BIN','areas':('ST09_00.BIN',None,None,None,None,None,None,None,None),
       # Event 0x17 (23): the rescue (handler 0x8010074C, timeline 0x8011DD7C, camera 0x8011DD8C).
       'ebd':{0:r'..\EMBIN\ST09_00.EBD'},'events':(23,),
       # Set 0 (0x80100B20(0)): the one record at 0x8011DD68, the trapped man.
       # 0x8011DF64: the trapped man's enemy/call-out box {min x, min z, w, d} (512 tiles).
       'stage_data':['8011DD68:20','8011DF64:4'],
       # E0/00 conditional spawns (slot array 0x8011E430[9] -> 0x8011CC68, nine
       # areas). Area 0: six class 20/03 and nine 20/19 Reaverbots, flags 0x611..0x621.
       'spawn':(0x8011E430,9)},
    # Stage 0x0C (forest path, S2): one area; ST0C.BIN holds the overlay, the
    # map quartet, ST0C_00A.EBD and ST0C_00.MSG. No arrival event.
    0x0C:{'container':'ST0C.BIN','areas':('ST0C.BIN',),'ebd':r'..\EMBIN\ST0C_00A.EBD','events':(),
          # Stage init 0x80100DE8: 0x8001E4C4(0x8010CB98, 0x8010CBA0 + 8 * 0x800C1B62); 6 rows.
          'door_locks':(0x8010CB98,6),
          # The ruin guard's record and ST0C's generic NPC tables (stage.l3sd).
          'stage_data':['8010CB70:20','8010D398:112','8010D454:64','8010D4C0:112']},
}
STAGE_QUARTET_LOADS={'_MAP.IDX':0x8015C000,'_MAP.MDT':0x80164000,'.STG':0x80194000,'.HED':0x8013A000}

@dataclass
class Res:
    container: Path; offset:int; typ:int; size:int; load:int; internal:str
    @property
    def payload_start(self): return self.offset+SECTOR

def iter_resources(container:Path):
    d=container.read_bytes()
    for off in range(0,max(0,len(d)-SECTOR+1),SECTOR):
        ps=off+0x40; z=d.find(b'\0',ps,min(ps+256,len(d)))
        if z<0: continue
        try: internal=d[ps:z].decode('ascii')
        except UnicodeDecodeError: continue
        if not internal.startswith('..\\'): continue
        typ,size=struct.unpack_from('<II',d,off); load=struct.unpack_from('<I',d,off+0x0C)[0]
        yield Res(container,off,typ,size,load,internal)

def sha256(path:Path):
    h=hashlib.sha256();
    with path.open('rb') as f:
        for chunk in iter(lambda:f.read(1<<20),b''):h.update(chunk)
    return h.hexdigest()

def run(tool_dir:Path,*args:str):
    cmd=[str(tool_dir/args[0]),*map(str,args[1:])]
    print('+',' '.join(cmd)); subprocess.run(cmd,check=True)

def safe_name(internal:str):
    name=internal.replace('..\\','').replace('\\','__').replace('/','__')
    return ''.join(c if c.isalnum() or c in '._-' else '_' for c in name)

def _related(a:Path,b:Path)->bool:
    return a==b or a in b.parents or b in a.parents

def _publish_exclusive(stage:Path,out:Path)->None:
    """Atomically publish a directory without replacing even an empty output.

    POSIX rename() may replace an existing empty directory. Use the platform's
    no-replace operation instead; unsupported platforms fail safely.
    """
    if os.name=='nt':
        os.rename(stage,out)  # Windows rename rejects an existing destination.
        return
    libc=ctypes.CDLL(None,use_errno=True)
    if sys.platform=='darwin':
        rename=getattr(libc,'renamex_np',None)
        if rename is None: raise RuntimeError('exclusive directory publication unavailable')
        rename.argtypes=[ctypes.c_char_p,ctypes.c_char_p,ctypes.c_uint]
        result=rename(os.fsencode(stage),os.fsencode(out),4)  # RENAME_EXCL
    elif sys.platform.startswith('linux'):
        rename=getattr(libc,'renameat2',None)
        if rename is None: raise RuntimeError('exclusive directory publication unavailable')
        rename.argtypes=[ctypes.c_int,ctypes.c_char_p,ctypes.c_int,ctypes.c_char_p,ctypes.c_uint]
        result=rename(-100,os.fsencode(stage),-100,os.fsencode(out),1)  # AT_FDCWD, RENAME_NOREPLACE
    else:
        raise RuntimeError('exclusive directory publication unavailable on this platform')
    if result:
        code=ctypes.get_errno()
        raise OSError(code,os.strerror(code),str(out))

def _write_actor_source_metadata(rock_neo:Path,runtime:Path,out:Path,manifest:dict)->None:
    """Emit exact-profile sidecars into unpublished staging; never overwrite.

    The shared metadata builder validates the exact owner EXE and source record
    identities. All payloads and provenance are prepared before writing; the
    outer pack publisher keeps any later failure from replacing an old pack.
    No session selector is chosen by cooking or area loading.
    """
    runtime,out,rock_neo=Path(runtime).resolve(),Path(out).resolve(),Path(rock_neo).resolve()
    if not runtime.is_relative_to(out) or any(_related(out,p) for p in (SOURCE_ROOT,rock_neo)):
        raise ValueError('actor metadata must stay in separate owner-local pack staging')
    if 'actor_source_metadata' in manifest:
        raise ValueError('actor metadata provenance already exists')
    packages,evidence=build_metadata(OwnerExe(rock_neo.read_bytes()))
    if any((runtime/name).exists() or (runtime/name).is_symlink() for name in packages):
        raise ValueError('actor metadata output already exists; choose fresh pack staging')
    provenance=dict(evidence)
    provenance['outputs']={name:{**evidence['outputs'][name],
        'path':str((runtime/name).relative_to(out))} for name in packages}
    provenance['runtime_selector_default']=False
    provenance['runtime_binding']='Optional exact session selector and source identity; unknown restore or missing metadata holds.'
    for name,data in packages.items():
        with (runtime/name).open('xb') as file: file.write(data)
    manifest['actor_source_metadata']=provenance

def _write_combat_sidecars(rock_neo:Path,dat:Path,runtime:Path,out:Path,manifest:dict)->None:
    """0.0.15.0 M1: deterministic EXE/ST00-overlay combat sidecars.

    Before 0.0.15.0 these exact profiles were cooked only into private
    research packs, so the one-command SD could not complete the source
    Buster->hit->reaction->defeat chain. Each cooker validates the supported
    owner EXE/overlay identity and embeds no retail values in source.
    The trace-observed RNG profile (source_rng.l3rg) is NOT cooked here.
    """
    image=Path(rock_neo).read_bytes()
    packages={
        'hit_proxy_rules.l3pr':cook_hit_proxy_rules(image),
        'class60_06.l3c6':cook_class60_06(dat),
        'actor_reactions.l3r7':cook_reaction_profile(image,dat),
        'actor_angle.l3ref':cook_actor_angle(image),
    }
    if any((runtime/name).exists() for name in packages):
        raise ValueError('combat sidecar output already exists; choose fresh pack staging')
    for name,data in packages.items():
        with (runtime/name).open('xb') as file: file.write(data)
    manifest['combat_sidecars']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
        'default_enabled':True,'runtime_gate':'SOURCE_ACTOR_PROXY (0.0.15.0 default ON)',
        'outputs':{name:{'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),
            'path':str((runtime/name).relative_to(out))} for name,data in packages.items()},
        'not_cooked':['source_rng.l3rg requires an observed PCSX-Redux trace; copy the private profile separately']}

def build_pack(dat_dir:Path,host_build_dir:Path,out_dir:Path,
               with_indexed:bool=False,with_material_cache:bool=False)->Path:
    dat,tools=Path(dat_dir).resolve(),Path(host_build_dir).resolve()
    requested=Path(out_dir)
    if requested.is_symlink(): raise ValueError('output must not be a symlink')
    out=requested.resolve()
    owner=dat.parent.parent  # Required extraction layout: owner/CDDATA/DAT.
    if any(_related(out,p) for p in (SOURCE_ROOT,owner,dat,tools)):
        raise ValueError('output must be separate from source, owner data and host tools')
    if out.exists(): raise ValueError('output already exists; choose a fresh output directory')
    if not dat.is_dir(): raise ValueError('DAT directory not found')
    required_tools=['l3cook_st00','l3cook_render','l3cook_map_init','l3cook_st00_flow','l3cook_st00_spawn','l3cook_pbd','l3cook_player_comp','l3cook_anim','l3cook_skeleton','l3cook_msg','l3cook_ebd']
    if with_indexed: required_tools += ['l3cook_texture','l3cook_palette']
    if with_material_cache: required_tools += ['l3cook_material_cache','l3cook_player_material_cache','l3cook_actor_material_cache','l3cook_negative_materials','l3cook_scene_e0_material','l3cook_scene_actor40_material','l3cook_palette_bank','l3cook_frontend_materials','l3cook_bottom_gauge','l3cook_intro_materials','l3cook_word_materials','l3cook_font_materials']
    for t in required_tools:
        if not (tools/t).is_file(): raise ValueError(f'missing host tool: {tools/t}')
    for name in CORE_CONTAINERS:
        if not (dat/name).is_file(): raise ValueError(f'missing tutorial container: {name}')
    if not (owner/'ROCK_NEO.EXE').is_file(): raise ValueError('ROCK_NEO.EXE not found beside CDDATA')
    out.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.'+out.name+'-staging-',dir=out.parent) as stage:
        _cook_pack(dat,tools,Path(stage),with_indexed,with_material_cache)
        _publish_exclusive(Path(stage),out)
    return out

def _cook_pack(dat:Path,tools:Path,out:Path,with_indexed:bool,with_material_cache:bool)->None:
    (out/'legends3ds/tutorial').mkdir(parents=True)
    runtime=out/'legends3ds/tutorial'; manifest={'format':1,'source':'user-owned Mega Man Legends USA DAT directory','generated':True,'resources':[]}
    with tempfile.TemporaryDirectory(prefix='l3tutorial-') as td0:
        td=Path(td0); found={}
        resources=[]
        for cname in CORE_CONTAINERS:
            cp=dat/cname
            if not cp.exists(): continue
            for r in iter_resources(cp):
                resources.append(r)
                wanted = {**TYPE0_WANTED, **TYPE0_OPTIONAL}
                if r.internal in wanted and r.internal not in found:
                    if r.typ!=0: raise RuntimeError(f'{r.internal}: expected type 0, got {r.typ}')
                    if r.internal in TYPE0_OPTIONAL and r.load != 0x80139F00:
                        raise RuntimeError(f'{r.internal}: unsupported HD2 load address')
                    dst=td/wanted[r.internal]; dst.parent.mkdir(parents=True,exist_ok=True)
                    data_all=r.container.read_bytes()
                    if r.payload_start+r.size>len(data_all): raise RuntimeError(f'{r.container.name}:{r.internal}: type-0 payload out of bounds')
                    data=data_all[r.payload_start:r.payload_start+r.size]; dst.write_bytes(data)
                    found[r.internal]=(r,dst)
        missing=[k for k in TYPE0_WANTED if k not in found]
        if missing: raise RuntimeError('missing required tutorial resources: '+', '.join(missing))
        # Preserve required-resource diagnostics before the strict owner gate.
        # Sidecars enter the normal inventory below; provenance stays in the
        # existing manifest, without an EXE or extra JSON runtime payload.
        head_selection=select_fresh_player_head((dat.parent.parent/'ROCK_NEO.EXE').read_bytes(),dat)
        if head_selection['internal'] not in found:
            raise RuntimeError('Selected fresh original head resource was not collected')
        manifest['player_head_selection']=head_selection
        _write_actor_source_metadata(dat.parent.parent/'ROCK_NEO.EXE',runtime,out,manifest)
        fade_package,fade_evidence=cook_source_fade((dat.parent.parent/'ROCK_NEO.EXE').read_bytes(),steps=True)
        (runtime/'source_fade.l3fd').write_bytes(fade_package)
        manifest['source_fade_startup']={**fade_evidence,
            'path':str((runtime/'source_fade.l3fd').relative_to(out)),
            'status':'SOURCE_BACKED_PARTIAL','scheduler_completion':'UNKNOWN'}
        phase5_package,phase5_evidence=cook_source_event_phase5(
            (dat.parent.parent/'ROCK_NEO.EXE').read_bytes(),dat/'ST00.BIN',dat/'ST00_00.BIN')
        (runtime/'source_event_phase5.l3p5').write_bytes(phase5_package)
        manifest['source_event_phase5']={**phase5_evidence,
            'path':str((runtime/'source_event_phase5.l3p5').relative_to(out))}
        phase6_package,phase6_evidence=cook_source_event_phase6(
            (dat.parent.parent/'ROCK_NEO.EXE').read_bytes(),dat/'ST00.BIN')
        (runtime/'source_event_phase6.l3p6').write_bytes(phase6_package)
        manifest['source_event_phase6']={**phase6_evidence,
            'path':str((runtime/'source_event_phase6.l3p6').relative_to(out))}
        scene_view_package=cook_source_scene_view((dat.parent.parent/'ROCK_NEO.EXE').read_bytes())
        (runtime/'source_scene_view.l3sv').write_bytes(scene_view_package)
        manifest['source_scene_view']={'format':1,'optional':True,
            'runtime_gate':'SOURCE_EVENT_BOOT=1','default_enabled':False,
            'status':'SOURCE_BACKED_PARTIAL','projection_lifecycle':'EXPLICIT_FRESH_EXECUTABLE',
            'owner_exe_sha256':sha256(dat.parent.parent/'ROCK_NEO.EXE'),
            'path':str((runtime/'source_scene_view.l3sv').relative_to(out)),
            'tracked_actor_camera':'UNKNOWN','target_point_camera':'UNKNOWN','retail_parity':False}
        stage=td/'stage'; player=td/'player'; messages=td/'messages'
        hd2_args = [stage/'ST00.HD2'] if r'..\SCR\DATA\ST00.HD2' in found else []
        run(tools,'l3cook_st00',stage/'ST00_MAP.MDT',stage/'ST00_MAP.IDX',stage/'ST00.STG',stage/'ST00.HED',runtime/'st00.l3map',*hd2_args)
        run(tools,'l3cook_render',stage/'ST00_MAP.MDT',stage/'ST00_MAP.IDX',stage/'ST00.STG',stage/'ST00.HED',runtime/'st00.l3render',*hd2_args)
        run(tools,'l3cook_map_init',stage/'ST00_MAP.MDT',stage/'ST00_MAP.IDX',stage/'ST00.STG',stage/'ST00.HED',
            runtime/'st00.l3map',runtime/'st00.l3render',runtime/'st00.l3init','--stage0-startup',*hd2_args)
        manifest['map_initialization']={'format':'L3MI/1','status':'SOURCE_BACKED_PARTIAL',
            'profile':'stage0_startup','section_kind':35,'cooked':'legends3ds/tutorial/st00.l3init',
            'source_routine':'0x8003A3B4','writer':'0x8003A434',
            'admission':'first low24 descriptor match before HED zero terminator or512-entry cap',
            'seed':'unsigned primary-near render-header halfword at+2',
            'bindings':'full cooked L3MP and L3RG CRC32; original raw6 and neutral record identities',
            'evidence':'docs/research_01417/IDX_MATERIALIZATION_WRITER_AUDIT.md',
            'limits':'stage0 startup only; later variant mutations and resumed state remain unbound',
            'source_resources':[{ 'internal':internal,'sha256':sha256(found[internal][1])}
                for internal in (r'..\MAP\DATA\ST00_MAP.IDX',r'..\SCR\DATA\ST00.HED',r'..\SCR\DATA\ST00.STG')]}
        run(tools,'l3cook_st00_flow',stage/'R3_ST00.BIN',runtime/'st00.l3flow')
        run(tools,'l3cook_st00_spawn',stage/'R3_ST00.BIN',runtime/'st00.l3spawn')
        # E0/06 tutorial message-trigger lists (0x8011CC9C), neutral L3TR/1.
        subprocess.run([sys.executable,str(Path(__file__).with_name('cook_source_tutorial_triggers.py')),
                        '--overlay',str(stage/'R3_ST00.BIN'),'--out',str(runtime/'st00.l3tr')],check=True)
        # Post-win events: event 3 (0x80102058, flag 0x606) and event 2
        # (0x8010194C, flag 0x605, Area 4). Event 2's constructor loops over 14
        # spawn records at 0x8011B388, which the importer sees as one constant.
        for ev,extra in (('3',[]),('2',['--extra','8011B388:280'])):
            subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_cutscene.py'),
                '--exe',str(dat.parent.parent/'ROCK_NEO.EXE'),'--overlay',str(stage/'R3_ST00.BIN'),
                '--event',ev,'--stage','0',*extra,'--out',str(runtime/f'st00_event{ev}.l3cs')],check=True)
        # New Game opening, ST00 event 1 (0x801010C4): the flag poll table
        # (0x8011ADF8), phase-2 sound/command records (0x8001B33C/0x8001D58C),
        # the command's cold CD metadata, and the scene's lift/effect windows.
        # Read by main.cpp's optional actor-metadata loader.
        overlay_bytes=(stage/'R3_ST00.BIN').read_bytes()
        exe_bytes=(dat.parent.parent/'ROCK_NEO.EXE').read_bytes()
        (runtime/'source_event.l3ep').write_bytes(cook_source_event_poll(overlay_bytes))
        (runtime/'source_event_phase2.l3eq').write_bytes(cook_source_event_phase2(exe_bytes)[0])
        (runtime/'source_event_command.l3ec').write_bytes(cook_source_event_command(exe_bytes)[0])
        (runtime/'source_prop_lift.l3pl').write_bytes(cook_source_prop_lift(overlay_bytes))
        (runtime/'source_effect_dispatch.l3f2').write_bytes(cook_source_effect_dispatch(overlay_bytes))
        (runtime/'source_palette_c0.l3c0').write_bytes(cook_source_palette_c0(overlay_bytes))
        for key,name in (('source_prop_lift','source_prop_lift.l3pl'),('source_effect_dispatch','source_effect_dispatch.l3f2')):
            manifest[key]={'format':1,'optional':True,'default_enabled':False,'runtime_gate':'SOURCE_EVENT_BOOT=1',
                'status':'SOURCE_BACKED_PARTIAL','path':'legends3ds/tutorial/'+name}
        manifest['opening_event1']={'status':'SOURCE_BACKED_PARTIAL',
            'paths':[f'legends3ds/tutorial/{n}' for n in ('source_event.l3ep','source_event_phase2.l3eq',
                'source_event_command.l3ec','source_prop_lift.l3pl','source_effect_dispatch.l3f2')]}

        # Exact fixed-point reference table used by the original movement path.
        # The EXE is inferred from the normal extraction layout
        #   extracted/ROCK_NEO.EXE + extracted/CDDATA/DAT/
        # and is never copied to the runtime pack.  Only the pointer-free table
        # produced by the local cooker is retained.
        rock_neo=dat.parent.parent/'ROCK_NEO.EXE'
        if not rock_neo.is_file():
            raise RuntimeError(f'ROCK_NEO.EXE not found beside CDDATA: {rock_neo}')
        subprocess.run([sys.executable, str(Path(__file__).with_name('cook_reference_tables.py')),
                        str(rock_neo),str(runtime/'reference.l3ref')],check=True)
        pout=runtime/'player'; pout.mkdir()
        # The five banks come from the original renderer's mesh set (0x8002786C /
        # 0x800898EC) for the tutorial loadout +0x170=0, +0x171=1: set 2, whose
        # left arm is the Buster arm PL00L04P (0.0.15.10..: PL00L00P, set 0).
        meshes=select_player_meshes(rock_neo.read_bytes(),
            {r.load:internal for internal,(r,_) in found.items() if internal.endswith('P.PBD')},0,1)
        if meshes['resources']['head']!=head_selection['resource']:
            raise RuntimeError('0x8002786C head bank differs from the fresh head selection')
        manifest['player_mesh_set']=meshes
        model_names=[(meshes['resources'][slot],slot+'.l3model') for slot in ('body','head','right','left','feet')]
        for src,dst in model_names: run(tools,'l3cook_pbd',player/src,pout/dst)
        # Set 0 (+0x171 == 0: town areas, 0x800B55FE == 0 at area entry, see
        # BUSTER_ARM_MESH_SET.md) differs only in its arm banks. Cook the ones
        # that differ from set 2 as *_set0.l3model; the runtime swaps them per area.
        meshes0=select_player_meshes(rock_neo.read_bytes(),
            {r.load:internal for internal,(r,_) in found.items() if internal.endswith('P.PBD')},0,0)
        manifest['player_mesh_set0']=meshes0
        set0_extra=[]
        for slot in ('right','left'):
            if meshes0['resources'][slot]!=meshes['resources'][slot]:
                run(tools,'l3cook_pbd',player/meshes0['resources'][slot],pout/f'{slot}_set0.l3model')
                set0_extra.append(pout/f'{slot}_set0.l3model')
        run(tools,'l3cook_player_comp',*[player/x for x,_ in model_names],pout/'player.l3pc')
        def load(internal): return found[internal][0].load
        run(tools,'l3cook_anim',player/'PL00M00S.PBD',hex(load(r'..\PLBIN\PL00M00S.PBD')),player/'PL00M00M.PBD',hex(load(r'..\PLBIN\PL00M00M.PBD')),pout/'main.l3anim')
        run(tools,'l3cook_skeleton',player/'PL00M00M.PBD',hex(load(r'..\PLBIN\PL00M00M.PBD')),pout/'main.l3skel')
        subprocess.run([sys.executable,str(Path(__file__).with_name('cook_source_buster_profile.py')),
                        '--exe',str(rock_neo),'--out',str(pout/'buster.l3bp')],check=True)
        # 0x80034EB8 lock-on window 0x8008994C and image target mode 0x80097D02.
        subprocess.run([sys.executable,str(Path(__file__).with_name('cook_source_player_target.py')),
                        '--exe',str(rock_neo),'--out',str(pout/'target.l3tg')],check=True)
        # 0x80046B34 / subtype-0x87 reward pickup tables.
        subprocess.run([sys.executable,str(Path(__file__).with_name('cook_source_reward_profile.py')),
                        '--exe',str(rock_neo),'--out',str(runtime/'reward.l3rw')],check=True)
        manifest['source_reward_profile']={'format':'L3RW/1','status':'SOURCE_BACKED_PARTIAL',
            'expansion':'0x80046B34','pickup':'0x8004602C states 0x8008A6A8','collection':'0x80046A0C',
            'limits':['pickup model/sparkle rendering','RNG chronology CANDIDATE shared stream']}
        _write_combat_sidecars(rock_neo,dat,runtime,out,manifest)
        manifest['source_buster_profile']={'format':'L3BP/1','status':'SOURCE_BACKED_PARTIAL',
            'selection_count':16,'fresh_lane_initialization':'0x80037534',
            'limits':['weapon selection changes','alternate limb pose bank','projectile callback']}
        manifest['source_player_target']={'format':'L3TG/2','status':'SOURCE_BACKED_PARTIAL',
            'window':'0x8008994C','target_mode':'0x80097D02 image byte (CANDIDATE: no writer found)'}
        run(tools,'l3cook_anim',player/'PL00R00S.PBD',hex(load(r'..\PLBIN\PL00R00S.PBD')),player/'PL00R00M.PBD',hex(load(r'..\PLBIN\PL00R00M.PBD')),pout/'right.l3anim')
        # Left-arm requests 0x60..0x7F (the Buster fire animations of
        # 0x800423DC) use PL00L04S/M when +0x171 != 0, PL00L00S/M otherwise;
        # the loadout's mesh set says which (set 1/2 imply +0x171 != 0).
        arm='L04' if meshes['resources']['left']=='PL00L04P.PBD' else 'L00'
        run(tools,'l3cook_anim',player/f'PL00{arm}S.PBD',hex(load(f'..\\PLBIN\\PL00{arm}S.PBD')),
            player/f'PL00{arm}M.PBD',hex(load(f'..\\PLBIN\\PL00{arm}M.PBD')),pout/'left.l3anim')
        manifest['player_left_arm_animation']={'bank':f'PL00{arm}S/M','selector':'+0x171 (0x800321C8)',
            'status':'SOURCE_BACKED_PARTIAL'}
        mout=runtime/'messages'; mout.mkdir()
        run(tools,'l3cook_msg',messages/'st00_01.msg',mout/'st00_01.l3msg')
        run(tools,'l3cook_msg',messages/'st00_02.msg',mout/'st00_02.l3msg')

        # Pointer-free EBD rows plus opaque source resource bytes, retained locally
        # by the v2 cooker. No actor resource semantics are inferred here. ST00_02
        # intentionally reuses ST00_01's EBD payload on the disc, but receives its own
        # area-named runtime directory so area loading stays table-driven.
        eout=runtime/'ebd'; eout.mkdir()
        ebd_internal={
            'ST00_00.BIN':r'..\EMBIN\ST00_00.EBD',
            'ST00_01.BIN':r'..\EMBIN\ST00_01.EBD',
            'ST00_02.BIN':r'..\EMBIN\ST00_01.EBD',
            'ST00_03.BIN':r'..\EMBIN\ST00_03.EBD',
            'ST00_04.BIN':r'..\EMBIN\ST00_04.EBD',
        }
        for area_index,cname in enumerate(ebd_internal):
            cp=dat/cname
            wanted=ebd_internal[cname]
            matches=[r for r in iter_resources(cp) if r.internal == wanted]
            if len(matches)!=1: raise RuntimeError(f'{cname}: expected exactly one {wanted}, got {len(matches)}')
            r=matches[0]
            if r.typ!=0: raise RuntimeError(f'{cname}:{wanted}: expected type 0, got {r.typ}')
            raw=cp.read_bytes()[r.payload_start:r.payload_start+r.size]
            if len(raw)!=r.size: raise RuntimeError(f'{cname}:{wanted}: payload out of bounds')
            ep=td/f'ebd_{area_index:02d}.bin'; ep.write_bytes(raw)
            run(tools,'l3cook_ebd',ep,hex(r.load),eout/f'area_{area_index:02d}.l3ebd')

        if with_material_cache:
            # Build one terrain material cache per tutorial sub-area. PS1 VRAM is stateful,
            # so global/player resources are ordered first, ST00 common resources next, and
            # the selected area container last. The cache cooker uses last-writer semantics.
            mout=runtime/'materials'; mout.mkdir()
            negative_args = []
            if known_negative_material_overlay((stage/'R3_ST00.BIN').read_bytes()):
                negative_path = runtime/'st00.l3nm'
                run(tools,'l3cook_negative_materials',stage/'R3_ST00.BIN',negative_path)
                negative_args = ['--negative-materials',negative_path]
                manifest['negative_materials'] = {'status':'SOURCE_BACKED_PARTIAL',
                    'source_sha256':NEGATIVE_OVERLAY_SHA256,
                    'evidence':'Measured USA overlay; five area-local tables of 32 slots with 25 authored rows'}
            else:
                manifest['negative_materials'] = {'status':'UNKNOWN',
                    'evidence':'Overlay identity does not match the measured table profile; material fallback retained'}
            upload_prefix=[dat/'INIT_DAT.BIN',dat/head_selection['container'],dat/'ARM00R.BIN',dat/'ARM00L.BIN',dat/'LEG00.BIN',dat/'ST00.BIN']
            for area_index in range(5):
                area_container=dat/f'ST00_{area_index:02d}.BIN'
                run(tools,'l3cook_material_cache',stage/'ST00_MAP.MDT',stage/'ST00_MAP.IDX',stage/'ST00.STG',stage/'ST00.HED',
                    str(area_index),mout/f'area_{area_index:02d}.l3mc',*upload_prefix,area_container,*negative_args,
                    '--ramp-out',mout/f'area_{area_index:02d}.l3cr',
                    # Area 0's object list spawns the C0/03 palette object (0x8002ED6C):
                    # its CLUT rows are written at runtime, keep those pages' indices.
                    *(['--runtime-palettes'] if area_index==0 else []))
                # Player meshes use their own TPAGE/CLUT words. Cook a parallel
                # per-area cache so stage-local face/palette uploads can replace
                # the common player pages with the same last-writer semantics.
                run(tools,'l3cook_player_material_cache',
                    pout/'body.l3model',pout/'head.l3model',pout/'right.l3model',pout/'left.l3model',pout/'feet.l3model',
                    mout/f'player_area_{area_index:02d}.l3mc',*set0_extra,*upload_prefix,area_container)
                # Effect pages: the subtype-0x83 puff page (TPAGE 0x2E) comes
                # from the common file loaded at boot (EXIT_SUP; DEMO_DAT holds
                # the same common bank), the subtype-0x80 burst page (0x2B)
                # from ST00_01, which Area 2 inherits because the tutorial
                # reaches it from Area 1 (CANDIDATE upload order).
                inherited=[dat/'ST00_01.BIN'] if area_index==2 else []
                run(tools,'l3cook_actor_material_cache',eout/f'area_{area_index:02d}.l3ebd',
                    mout/f'actor_area_{area_index:02d}.l3mc',dat/'EXIT_SUP.BIN',*upload_prefix,*inherited,area_container)
            # Independent original E0 material words and ordered initial VRAM
            # snapshot. This is optional/default OFF; it never establishes live
            # animated palette chronology or borrows class20 material rules.
            scene_uploads=[*upload_prefix,dat/'ST00_00.BIN']
            scene_path=mout/'scene_e0_initial.l3sm'
            run(tools,'l3cook_scene_e0_material',runtime/'source_event_phase5.l3p5',
                eout/'area_00.l3ebd',scene_path,*scene_uploads)
            # Family-C0 palette bank (0x800AD168 rows 0..31) for the same batch.
            run(tools,'l3cook_palette_bank',mout/'palette_bank_00.l3pb',*scene_uploads)
            # The opening's class-40 actor (event+24) material pages, same
            # initial upload batch as the E0 snapshot.
            run(tools,'l3cook_scene_actor40_material',runtime/'source_event_phase5.l3p5',
                eout/'area_00.l3ebd',mout/'scene_actor40_initial.l3sm',*scene_uploads)
            manifest['scene_actor40_materials']={'format':1,'optional':True,
                'runtime_gate':'SOURCE_SCENE_TEXTURES=1','default_enabled':False,
                'snapshot':'INITIAL_UPLOAD_BATCH','chronology':'SOURCE_BACKED_PARTIAL',
                'live_palette':'UNKNOWN','path':str((mout/'scene_actor40_initial.l3sm').relative_to(out)),
                'uploads':[{'name':path.name,'sha256':sha256(path)} for path in scene_uploads]}
            manifest['scene_materials']={'format':1,'optional':True,
                'runtime_gate':'SOURCE_SCENE_TEXTURES=1','default_enabled':False,
                'snapshot':'INITIAL_UPLOAD_BATCH','chronology':'SOURCE_BACKED_PARTIAL',
                'live_palette':'UNKNOWN','path':str(scene_path.relative_to(out)),
                'uploads':[{'name':path.name,'sha256':sha256(path)} for path in scene_uploads]}
            # Title screen (front end, docs/research_01516/FRONTEND_TITLE.md):
            # the logo / PRESS START / menu pages from DEMO_DAT.BIN.
            if (dat/'DEMO_DAT.BIN').is_file():
                run(tools,'l3cook_frontend_materials',dat/'DEMO_DAT.BIN',mout/'frontend.l3mc')
                # Bottom-screen life gauge art (GAUGE01u.TIM; ROCK_NEO 0x8005C9BC).
                run(tools,'l3cook_bottom_gauge',dat/'DEMO_DAT.BIN',mout/'hud_gauge.l3ui')
                manifest['hud_gauge']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str((mout/'hud_gauge.l3ui').relative_to(out)),
                    'source':'DEMO_DAT.BIN GAUGE01u.TIM; sprite table ROCK_NEO 0x8008D37C (cell clut 0x3E75 CANDIDATE)'}
                manifest['frontend_materials']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str((mout/'frontend.l3mc').relative_to(out)),
                    'source':'DEMO_DAT.BIN NTITLEU/NTITLE5U/EM0000 (CANDIDATE: the Servbot page); words from ROCK_NEO 0x80013FB8/0x80014394/0x8001456C and DEMO_DAT.EBD'}
            # Game over (main phase 9, ROCK_NEO 0x80016798): one 256x128 4-bit
            # quad, GetTPage(0,0,320,256) | GetClut(0,0x1F0) << 16 (0x80016DAC),
            # whose only image is GAMEOVER.BIN (Cd_read_comb in sub-phase 2).
            if (dat/'GAMEOVER.BIN').is_file():
                with tempfile.TemporaryDirectory() as gtd:
                    gw=Path(gtd)/'gameover_words.txt'; gw.write_text('7c000015\n')
                    run(tools,'l3cook_word_materials',mout/'gameover.l3mc',gw,dat/'GAMEOVER.BIN')
                manifest['gameover_material']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str((mout/'gameover.l3mc').relative_to(out)),
                    'source':'GAMEOVER.BIN; word from ROCK_NEO 0x80016DAC'}
            # Pre-title narration (ST01 event 71, docs/research_01516/INTRO_EVENT71.md):
            # the text-crawl pages OPENG0..3 from ST01.BIN.
            # Plus the background layers (descriptor table 0x80100D5C[0], the
            # 0x80022FD4 input) and the tile pages ST01BG00..02 they use.
            if (dat/'ST01.BIN').is_file():
                st01=[r for r in iter_resources(dat/'ST01.BIN') if r.internal.upper()==r'..\PROGBIN\R3_ST01.BIN']
                if len(st01)!=1 or st01[0].typ!=0: raise RuntimeError('ST01.BIN: expected one type-0 R3_ST01.BIN')
                op=td/'r3_st01.bin'; op.write_bytes((dat/'ST01.BIN').read_bytes()[st01[0].payload_start:st01[0].payload_start+st01[0].size])
                bg_words=td/'intro_bg_words.txt'
                subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_intro_bg.py'),
                    '--overlay',str(op),'--out',str(runtime/'intro_bg.l3bg'),'--words',str(bg_words)],check=True)
                # The airship (ST01_00.EBD class 0x20/0x0A, constructor record 0x80100F1C).
                emb=[r for r in iter_resources(dat/'ST01.BIN') if r.internal.upper()==r'..\EMBIN\ST01_00.EBD']
                if len(emb)!=1 or emb[0].typ!=0: raise RuntimeError('ST01.BIN: expected one type-0 ST01_00.EBD')
                iout=runtime/'intro'; iout.mkdir(exist_ok=True)
                eb=td/'st01_00.ebd'; eb.write_bytes((dat/'ST01.BIN').read_bytes()[emb[0].payload_start:emb[0].payload_start+emb[0].size])
                run(tools,'l3cook_ebd',eb,hex(emb[0].load),iout/'intro.l3ebd')
                run(tools,'l3cook_intro_materials',dat/'ST01.BIN',mout/'intro.l3mc',bg_words,iout/'intro.l3ebd')
                manifest['intro_materials']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str((mout/'intro.l3mc').relative_to(out)),
                    'source':'ST01.BIN OPENG0..3 + ST01BG00..02; words from R3_ST01 0x80100A70 (tpage 21+page | 0x20, CLUT 0x7C00) and the 0x80100D5C layer tiles'}
                manifest['intro_bg']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str((runtime/'intro_bg.l3bg').relative_to(out)),
                    'source':'R3_ST01 0x80100D5C[0] descriptors (0x80022FD4); camera-scroll layers not ported'}
            # Title attract scene (ST07 event 10, docs/research_01516/ATTRACT_EVENT10.md):
            # the ST07 map/render and map areas 1-4 (event+8 selects the area;
            # area 0 is the exterior, no terrain) with ST07_00's pages.
            if (dat/'ST07.BIN').is_file() and (dat/'ST07_00.BIN').is_file():
                aout=runtime/'attract'; aout.mkdir(exist_ok=True)
                st07=td/'st07'; st07.mkdir(exist_ok=True)
                names={r'..\MAP\DATA\ST07_MAP.IDX':'ST07_MAP.IDX',r'..\MAP\DATA\ST07_MAP.MDT':'ST07_MAP.MDT',
                       r'..\SCR\DATA\ST07.STG':'ST07.STG',r'..\SCR\DATA\ST07.HED':'ST07.HED'}
                core=(dat/'ST07.BIN').read_bytes()
                for r in iter_resources(dat/'ST07.BIN'):
                    if r.internal in names and r.typ==0: (st07/names[r.internal]).write_bytes(core[r.payload_start:r.payload_start+r.size])
                if not all((st07/n).is_file() for n in names.values()): raise RuntimeError('ST07.BIN: map/stage resources missing')
                maps=[st07/'ST07_MAP.MDT',st07/'ST07_MAP.IDX',st07/'ST07.STG',st07/'ST07.HED']
                run(tools,'l3cook_st00',*maps,aout/'st07.l3map')
                run(tools,'l3cook_render',*maps,aout/'st07.l3render')
                # Stage init: IDX raw6 = the render header seed (oracle: 1 in ST07),
                # which selects the descriptors' +4 contact lists (0x8005172C).
                run(tools,'l3cook_map_init',*maps,aout/'st07.l3map',aout/'st07.l3render',aout/'st07.l3init','--stage0-startup')
                for area_index in range(1,5):
                    run(tools,'l3cook_material_cache',*maps,str(area_index),aout/f'area_{area_index:02d}.l3mc',
                        dat/'INIT_DAT.BIN',dat/'ST07.BIN',dat/'ST07_00.BIN','--ramp-out',aout/f'area_{area_index:02d}.l3cr')
                # Event 10's cutscene package,
                # the area-0 background layers (0x80105658[0]) and their pages.
                pr=[r for r in iter_resources(dat/'ST07.BIN') if r.internal.upper()==r'..\PROGBIN\R3_ST07.BIN']
                if len(pr)!=1 or pr[0].typ!=0: raise RuntimeError('ST07.BIN: expected one type-0 r3_st07.bin')
                op7=st07/'r3_st07.bin'; op7.write_bytes(core[pr[0].payload_start:pr[0].payload_start+pr[0].size])
                # The cutscene importer finds event 10's timelines, camera
                # programs, spawns, CD/area requests; --extra carries the
                # phase-0 background rows 0x80106124, the 29 spawn records
                # 0x80105B8C, the Servbot behaviour table 0x8010663C and
                # Teisel's face scripts/tables 0x80106914.
                subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_cutscene.py'),
                    '--exe',str(dat.parent.parent/'ROCK_NEO.EXE'),'--overlay',str(op7),'--event','10','--stage','7',
                    '--extra','80106124:64','--extra','80105B8C:580','--extra','8010663C:100','--extra','80106914:72','--extra','80105780:240',
                    '--out',str(aout/'attract.l3cs')],check=True)
                bgw=td/'attract_bg_words.txt'
                subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_intro_bg.py'),
                    '--overlay',str(op7),'--out',str(aout/'attract_bg.l3bg'),'--words',str(bgw),'--stage','st07','--area','0'],check=True)
                # The cast: ST07_00.EBD (the ship 0x20/0x0B, Servbots, the Bonnes);
                # the class-0x20 mesh pages join the background pages.
                e7=[r for r in iter_resources(dat/'ST07_00.BIN') if r.internal.upper()==r'..\EMBIN\ST07_00.EBD']
                if len(e7)!=1 or e7[0].typ!=0: raise RuntimeError('ST07_00.BIN: expected one type-0 ST07_00.EBD')
                eb7=td/'st07_00.ebd'; eb7.write_bytes((dat/'ST07_00.BIN').read_bytes()[e7[0].payload_start:e7[0].payload_start+e7[0].size])
                run(tools,'l3cook_ebd',eb7,hex(e7[0].load),aout/'attract.l3ebd')
                run(tools,'l3cook_word_materials',aout/'attract_bg.l3mc',bgw,'--ebd',aout/'attract.l3ebd',
                    dat/'INIT_DAT.BIN',dat/'ST07.BIN',dat/'ST07_00.BIN')
                # The shadow sprite 0x8002CBDC (CLUT 0x3EF4 | TPAGE 0x45): page from
                # INIT_DAT; its grey-ramp palette matches the oracle's VRAM (832, 251)
                # during the scene word for word, and of the DAT containers only
                # ST02_00 holds those words (CANDIDATE source). Its own cache: in the
                # scene cache ST02_00, composed last, overwrote every mesh and
                # background page (the scrambled Servbots and the green quad).
                shw=td/'attract_shadow_words.txt'; shw.write_text('3ef40045\n')
                run(tools,'l3cook_word_materials',aout/'attract_shadow.l3mc',shw,
                    dat/'INIT_DAT.BIN',dat/'ST07.BIN',dat/'ST07_00.BIN',dat/'ST02_00.BIN')
                # The class-0x80 type-8 sprites: chimney smoke (CLUT 0x3D48 | TPAGE
                # 0x0E) and steam (0x3D4E | 0x2E), DEMO_DAT's pages and palettes; both
                # palettes match the oracle's VRAM (128/224, 245) during the scene
                # (ST02_00's smoke palette differs, so their own cache).
                fxw=td/'attract_fx_words.txt'; fxw.write_text('3d48000e\n3d4e002e\n')
                run(tools,'l3cook_word_materials',aout/'attract_fx.l3mc',fxw,dat/'DEMO_DAT.BIN')
                manifest['attract_stage']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                    'path':str(aout.relative_to(out)),
                    'source':'ST07.BIN map/stage + ST07_00.BIN pages; areas 1-4 (oracle: 0x800C1B61 = event+8)'}
            if (dat/'DEMO_DAT.BIN').is_file():
                # The title Servbot parade: the DEMO_DAT.EBD class-20 model and
                # the wave scripts + title camera from the EXE.
                demo=[r for r in iter_resources(dat/'DEMO_DAT.BIN') if r.internal==r'..\EMBIN\DEMO_DAT.EBD']
                if len(demo)!=1 or demo[0].typ!=0: raise RuntimeError('DEMO_DAT.BIN: expected one type-0 DEMO_DAT.EBD')
                fout=runtime/'frontend'; fout.mkdir(exist_ok=True)
                ep=td/'demo_dat.ebd'; ep.write_bytes((dat/'DEMO_DAT.BIN').read_bytes()[demo[0].payload_start:demo[0].payload_start+demo[0].size])
                run(tools,'l3cook_ebd',ep,hex(demo[0].load),fout/'title.l3ebd')
                subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_title_servbots.py'),
                    '--exe',str(dat.parent.parent/'ROCK_NEO.EXE'),'--out',str(fout/'servbots.l3ts')],
                    check=True,stdout=subprocess.DEVNULL)
                manifest['frontend_servbots']={'format':2,'status':'SOURCE_BACKED_PARTIAL',
                    'ebd':str((fout/'title.l3ebd').relative_to(out)),'scripts':str((fout/'servbots.l3ts').relative_to(out)),
                    'source':'DEMO_DAT.EBD class 0x20/0; ROCK_NEO 0x80080960..0x80082104; camera 0x80038370'}
                # The OPTION menu (front-end state 6): message windows over the
                # EXE's message data, drawn with the USA font page KAIFONT.BIN.
                if (dat/'KAIFONT.BIN').is_file():
                    run(tools,'l3cook_font_materials',dat/'KAIFONT.BIN',mout/'font.l3mc')
                    # In-game Start sub-screen: the GAUGE01u page CLUTs 0x3E75
                    # (status bar) and 0x3E77 (tile backdrop) for the bottom screen.
                    run(tools,'l3cook_frontend_materials',dat/'DEMO_DAT.BIN',mout/'subscreen.l3mc','3E75000D','3E77000D')
                    if (dat/'SUB_KEY.BIN').is_file():   # SUB01.TIM: Special Items grid boxes and icons
                        run(tools,'l3cook_frontend_materials',dat/'SUB_KEY.BIN',mout/'subscreen_key.l3mc','3C48000C','3C49000C')
                    if (dat/'SUB_WPN.BIN').is_file():   # SUB02U.TIM: Buster Parts header, labels, gauges
                        run(tools,'l3cook_frontend_materials',dat/'SUB_WPN.BIN',mout/'subscreen_wpn.l3mc','3E80000C','3E81000C','3E82000C','3E83000C','3E84000C')
                    subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_option_menu.py'),
                        str(dat.parent.parent/'ROCK_NEO.EXE'),str(fout/'option.l3ex')]+(['--sub-key',str(dat/'SUB_KEY.BIN')] if (dat/'SUB_KEY.BIN').is_file() else []),check=True,stdout=subprocess.DEVNULL)
                    manifest['frontend_option']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
                        'font':str((mout/'font.l3mc').relative_to(out)),'messages':str((fout/'option.l3ex').relative_to(out)),
                        'source':'KAIFONT.BIN page (960,256); ROCK_NEO messages 0x8008B67C..0x8008BA7C, interpreter 0x80053B40'}
            manifest['actor_materials']={'format':1,'optional':True,'runtime_gate':'ACTOR_TEXTURES=1',
                'default_enabled':False,'shade':'UNKNOWN','status':'SOURCE_BACKED_PARTIAL',
                'upload_order':'inherited ordered VRAM resources; live original VRAM comparison pending'}

        if with_indexed:
            iout=runtime/'indexed'; iout.mkdir()
            for r in resources:
                if r.typ not in (1,4,9): continue
                dst=iout/(safe_name(r.container.stem+'__'+r.internal)+('.l3tex' if r.typ==1 else '.l3pal'))
                if r.typ==1: run(tools,'l3cook_texture',r.container,r.internal,dst)
                else: run(tools,'l3cook_palette',r.container,r.internal,dst)
                manifest['resources'].append({'container':r.container.name,'internal':r.internal,'type':r.typ,'cooked':str(dst.relative_to(out))})
        for stage_number in sorted(EXTRA_STAGES):
            _cook_extra_stage(dat,tools,td,runtime,out,manifest,stage_number,head_selection,
                              runtime/'player',with_material_cache)
    for p in sorted(runtime.rglob('*')):
        if p.is_file(): manifest.setdefault('outputs',[]).append({'path':str(p.relative_to(out)),'bytes':p.stat().st_size,'sha256':sha256(p)})
    (runtime/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')

def _cook_extra_stage(dat:Path,tools:Path,td:Path,runtime:Path,out:Path,manifest:dict,
                      number:int,head_selection:dict,pout:Path,with_material_cache:bool)->None:
    """Cook one EXTRA_STAGES entry the same way ST00 is cooked above."""
    spec=EXTRA_STAGES[number]; code=f'ST{number:02X}'
    # Optional: the ST00 pack stays complete without the stage's containers.
    absent=[n for n in (spec['container'],*spec['areas']) if n and not (dat/n).is_file()]
    if absent:
        manifest.setdefault('stages',{})[f'st{number:02x}']={'status':'ABSENT','missing':sorted(set(absent))}
        return
    work=td/f'stage_{number:02x}'; work.mkdir()
    sout=runtime/'stages'/f'st{number:02x}'; (sout/'ebd').mkdir(parents=True)
    stage_container=dat/spec['container']
    # Keys by file-name suffix: STxx_MAP.IDX/MDT, STxx.STG/HED, R3_STxx.BIN.
    wanted={f'\\{code}{k}':k for k in STAGE_QUARTET_LOADS}
    wanted[f'\\R3_{code}.BIN']='overlay'
    got={}
    raw=stage_container.read_bytes()
    for r in iter_resources(stage_container):
        key=next((v for suffix,v in wanted.items() if r.internal.upper().endswith(suffix.upper())),None)
        if key and key not in got:
            if r.typ!=0: raise RuntimeError(f'{code} {r.internal}: expected type 0')
            if key=='overlay' and r.load!=0x80100000: raise RuntimeError(f'{code} overlay load base unsupported')
            if key!='overlay' and r.load!=STAGE_QUARTET_LOADS[key]: raise RuntimeError(f'{code} {r.internal}: unsupported load layout')
            data=raw[r.payload_start:r.payload_start+r.size]
            if len(data)!=r.size: raise RuntimeError(f'{code} {r.internal}: payload out of bounds')
            (work/key.strip('._')).write_bytes(data); got[key]=r
    missing=[k for k in wanted.values() if k not in got]
    if missing: raise RuntimeError(f'{code}: missing stage resources {missing}')
    # STxx.HD2 (0x80139F00, ahead of the HED) carries the bit-7 negative cells'
    # descriptor slots, as ST00.HD2 does; ST04/ST05/ST06 ship one.
    hd2_args=[]
    for r in iter_resources(stage_container):
        if r.internal.upper().endswith(f'\\{code}.HD2'.upper()):
            if r.typ!=0 or r.load!=OPTIONAL_LOADS['hd2']: raise RuntimeError(f'{code} {r.internal}: unsupported HD2 load layout')
            data=raw[r.payload_start:r.payload_start+r.size]
            if len(data)!=r.size: raise RuntimeError(f'{code} {r.internal}: payload out of bounds')
            (work/'HD2').write_bytes(data); hd2_args=[work/'HD2']; break
    quartet=[work/'MAP.MDT',work/'MAP.IDX',work/'STG',work/'HED']
    run(tools,'l3cook_st00',*quartet,sout/'map.l3map',*hd2_args)
    run(tools,'l3cook_render',*quartet,sout/'render.l3render',*hd2_args)
    run(tools,'l3cook_map_init',*quartet,sout/'map.l3map',sout/'render.l3render',sout/'init.l3init','--stage0-startup',*hd2_args)
    run(tools,'l3cook_st00_flow',work/'overlay',sout/'flow.l3flow','--stage',str(number))
    if 'spawn' in spec:
        slots,areas=spec['spawn']
        run(tools,'l3cook_st00_spawn',work/'overlay',sout/'spawn.l3spawn',hex(slots),str(number),str(areas))
    # Stage init door locks (0x8001E4C4's list and rows, copied from the overlay).
    if 'door_locks' in spec:
        list_addr,rows,*rest=spec['door_locks']; overrides=rest[0] if rest else ()
        ov=(work/'overlay').read_bytes(); o=list_addr-0x80100000
        if o<0 or o+8+rows*8>len(ov): raise RuntimeError(f'{code} door locks outside the overlay')
        tail=b''.join(f.to_bytes(2,'little')+bytes([r,0]) for f,r in overrides)
        (sout/'doors.l3door').write_bytes(b'L3DL'+bytes([2,0,rows,len(overrides)])+ov[o:o+8+rows*8]+tail)
    if 'stage_data' in spec:
        ov=(work/'overlay').read_bytes(); blocks=b''
        for item in spec['stage_data']:
            a,n=item.split(':'); a=int(a,16); n=int(n); o=a-0x80100000
            if o<0 or o+n>len(ov): raise RuntimeError(f'{code} stage data {item} outside the overlay')
            blocks+=a.to_bytes(4,'little')+n.to_bytes(4,'little')+ov[o:o+n]
        count=len(spec['stage_data'])
        if 'generic_npc' in spec:
            # A derived block: byte c = 1 when the class row of c starts with the generic NPC.
            table,fn=spec['generic_npc']; mask=bytearray(96)
            word=lambda a:int.from_bytes(ov[a-0x80100000:a-0x80100000+4],'little')
            for c in range(96):
                row=word(table+4*c)
                if 0x80100000<=row<0x80100000+len(ov)-4 and word(row)==fn: mask[c]=1
            blocks+=table.to_bytes(4,'little')+(96).to_bytes(4,'little')+bytes(mask); count+=1
        (sout/'stage.l3sd').write_bytes(b'L3SD'+(1).to_bytes(2,'little')+count.to_bytes(2,'little')+blocks)
    # Stage events (tools/cook_cutscene.py): eventN.l3cs, bound by the runtime.
    for event in spec.get('events',()):
        subprocess.run([sys.executable,str(Path(__file__).resolve().parent/'cook_cutscene.py'),
            '--exe',str(dat.parent.parent/'ROCK_NEO.EXE'),'--overlay',str(work/'overlay'),
            '--event',str(event),'--stage',str(number),'--out',str(sout/f'event{event}.l3cs'),
            *[a for x in spec.get('event_extra',{}).get(event,()) for a in ('--extra',x)],
            *[a for x in spec.get('event_cameras',{}).get(event,()) for a in ('--camera',x)]],check=True,stdout=subprocess.DEVNULL)
    for area_index,cname in enumerate(spec['areas']):
        if cname is None: continue
        cp=dat/cname
        ebd=spec['ebd'] if isinstance(spec['ebd'],str) else spec['ebd'][area_index]
        matches=[r for r in iter_resources(cp) if r.internal==ebd]
        if len(matches)!=1 or matches[0].typ!=0: raise RuntimeError(f'{cname}: expected one type-0 {ebd}')
        r=matches[0]; ep=work/f'ebd_{area_index:02d}.bin'
        ep.write_bytes(cp.read_bytes()[r.payload_start:r.payload_start+r.size])
        run(tools,'l3cook_ebd',ep,hex(r.load),sout/'ebd'/f'area_{area_index:02d}.l3ebd')
        # The area container's message file (..\mess\stSS_NN.msg; ST03 area 1
        # holds st03_00.msg), cooked as messages/area_NN.l3msg for the runtime's
        # per-area bank list.
        msgs=[m for m in iter_resources(cp) if m.internal.lower().startswith('..\\mess\\') and m.internal.lower().endswith('.msg')]
        if len(msgs)>1: raise RuntimeError(f'{cname}: more than one message file')
        if msgs:
            m=msgs[0]; mp=work/f'msg_{area_index:02d}.msg'
            mp.write_bytes(cp.read_bytes()[m.payload_start:m.payload_start+m.size])
            (sout/'messages').mkdir(exist_ok=True)
            run(tools,'l3cook_msg',mp,sout/'messages'/f'area_{area_index:02d}.l3msg')
    for area_index,variants in spec.get('area_variants',{}).items():
        for suffix,cname,ebd in variants:
            cp=dat/cname
            matches=[r for r in iter_resources(cp) if r.internal==ebd]
            if len(matches)!=1 or matches[0].typ!=0: raise RuntimeError(f'{cname}: expected one type-0 {ebd}')
            r=matches[0]; ep=work/f'ebd_{area_index:02d}{suffix}.bin'
            ep.write_bytes(cp.read_bytes()[r.payload_start:r.payload_start+r.size])
            run(tools,'l3cook_ebd',ep,hex(r.load),sout/'ebd'/f'area_{area_index:02d}{suffix}.l3ebd')
    if 'support_msg' in spec:
        sp=dat/spec['support_msg']
        msgs=[m for m in iter_resources(sp) if m.internal.lower().startswith('..\\mess\\') and m.internal.lower().endswith('.msg')]
        if len(msgs)!=1: raise RuntimeError(f"{spec['support_msg']}: expected one message file")
        m=msgs[0]; mp=work/'msg_support.msg'
        mp.write_bytes(sp.read_bytes()[m.payload_start:m.payload_start+m.size])
        (sout/'messages').mkdir(exist_ok=True)
        run(tools,'l3cook_msg',mp,sout/'messages'/'support.l3msg')
    if with_material_cache:
        mout=sout/'materials'; mout.mkdir()
        # Same VRAM order as ST00: boot/player containers, the stage container,
        # then the area container (last writer wins).
        # Negative (ground tile) cells: the overlay's own 0x800371A0 table, when
        # its identity is measured (ST03); otherwise the renderer's fallback.
        negative_args=[]
        if known_stage_negative_overlay(number,(work/'overlay').read_bytes()):
            run(tools,'l3cook_negative_materials',work/'overlay',sout/'negative.l3nm')
            negative_args=['--negative-materials',sout/'negative.l3nm']
        upload_prefix=[dat/'INIT_DAT.BIN',dat/head_selection['container'],dat/'ARM00R.BIN',dat/'ARM00L.BIN',dat/'LEG00.BIN',stage_container]
        for area_index,cname in enumerate(spec['areas']):
            if cname is None: continue
            area_container=dat/cname
            run(tools,'l3cook_material_cache',*quartet,str(area_index),mout/f'area_{area_index:02d}.l3mc',
                *upload_prefix,area_container,*negative_args,'--ramp-out',mout/f'area_{area_index:02d}.l3cr')
            run(tools,'l3cook_player_material_cache',
                pout/'body.l3model',pout/'head.l3model',pout/'right.l3model',pout/'left.l3model',pout/'feet.l3model',
                mout/f'player_area_{area_index:02d}.l3mc',*sorted(pout.glob('*_set0.l3model')),*upload_prefix,area_container)
            # Background layers (sky): the area setup's 0x80022FD4 table (L3BG v4)
            # and the pages its tile words use, same upload order (CANDIDATE).
            if f'st{number:02x}' in cook_intro_bg.STAGES:
                bg_pkg,bg_words=cook_intro_bg.cook((work/'overlay').read_bytes(),f'st{number:02x}',area_index)
                if bg_words:
                    (sout/'bg').mkdir(exist_ok=True)
                    (sout/'bg'/f'area_{area_index:02d}.l3bg').write_bytes(bg_pkg)
                    bgw=work/f'bg_words_{area_index:02d}.txt'; bgw.write_text(''.join(f'{w:08x}\n' for w in bg_words))
                    try: run(tools,'l3cook_word_materials',mout/f'bg_area_{area_index:02d}.l3mc',bgw,*upload_prefix,area_container)
                    except subprocess.CalledProcessError:
                        # CANDIDATE: an area whose own container lacks a sky page (ST06 area 3:
                        # tpage 0x1E) shows what an earlier area left in VRAM; area 0's
                        # container stands in for it. Still unresolved: no sky for the area.
                        first=spec['areas'][0]
                        try:
                            if area_index==0 or first is None: raise subprocess.CalledProcessError(1,'bg')
                            run(tools,'l3cook_word_materials',mout/f'bg_area_{area_index:02d}.l3mc',bgw,*upload_prefix,dat/first,area_container)
                        except subprocess.CalledProcessError:
                            print(f'bg: stage {number:02x} area {area_index}: sky pages unresolved, background skipped (CANDIDATE)')
                            (sout/'bg'/f'area_{area_index:02d}.l3bg').unlink(missing_ok=True)
                            (mout/f'bg_area_{area_index:02d}.l3mc').unlink(missing_ok=True)
            # Actor pages share the area's 32 GPU texture pages (kAreaTextureLimit)
            # with terrain, player and background pages; uploaded after the first
            # two and before the background (rebuild_actor_materials).
            used=sum(_l3mc_count(mout/f'{k}area_{area_index:02d}.l3mc') for k in ('','player_','bg_'))
            budget=['--page-budget',str(max(0,32-used))] if used else []
            run(tools,'l3cook_actor_material_cache',sout/'ebd'/f'area_{area_index:02d}.l3ebd',
                mout/f'actor_area_{area_index:02d}.l3mc',dat/'EXIT_SUP.BIN',*upload_prefix,area_container,*budget)
        for area_index,variants in spec.get('area_variants',{}).items():
            for suffix,cname,_ in variants:
                run(tools,'l3cook_actor_material_cache',sout/'ebd'/f'area_{area_index:02d}{suffix}.l3ebd',
                    mout/f'actor_area_{area_index:02d}{suffix}.l3mc',dat/'EXIT_SUP.BIN',*upload_prefix,
                    dat/spec['areas'][area_index],dat/cname)
    manifest.setdefault('stages',{})[f'st{number:02x}']={'format':1,'status':'SOURCE_BACKED_PARTIAL',
        'areas':len(spec['areas']),'path':str(sout.relative_to(out)),
        'flow':'l3cook_st00_flow --stage (overlay area setup tables)',
        'not_cooked':['events/poll','conditional spawns','messages','music','BG sky']}

def _l3mc_count(path):
    """Entry count of a cooked L3MC cache (0 when absent or not a real cache)."""
    try: b=path.read_bytes()
    except OSError: return 0
    return int.from_bytes(b[12:16],'little') if len(b)>=16 and b[:4]==b'L3MC' else 0

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('dat_dir',type=Path,help='User-owned extracted CDDATA/DAT directory')
    ap.add_argument('host_build_dir',type=Path,help='Directory containing built l3cook_* tools')
    ap.add_argument('out_dir',type=Path,help='Fresh generated local RomFS/tutorial pack directory')
    ap.add_argument('--with-indexed',action='store_true',help='Also cook individual type-1 textures and type-4/9 palettes from tutorial-loaded containers')
    ap.add_argument('--with-material-cache',action='store_true',help='Cook per-area load-order-aware ST00 material caches for the 3DS renderer')
    a=ap.parse_args()
    try:
        out=build_pack(a.dat_dir,a.host_build_dir,a.out_dir,a.with_indexed,a.with_material_cache)
    except (OSError,ValueError,RuntimeError,subprocess.CalledProcessError) as error:
        ap.exit(1,f'Tutorial pack failed: {error}\n')
    print(f'Pack complete: {out}')
    print(f'Files: {sum(1 for p in (out/"legends3ds/tutorial").rglob("*") if p.is_file())}')

if __name__=='__main__': main()
