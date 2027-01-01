#!/usr/bin/env python3
"""Compile a MegaManLegendsDecomp C source file for 3DS ARM32 (devkitARM) without
modifying the upstream decomp tree.

1. Preprocesses the C file with decomp_port/shim_include/ first in -I.
2. Rewrites PS1 literal pointer casts (scratchpad 0x1F80xxxx, main RAM 0x80xxxxxx,
   and kernel ToT 0x100) into offsets of g_psx_scratchpad / g_psx_ram / g_psx_kernel_tot.
3. Compiles the rewritten translation unit with arm-none-eabi-gcc.
"""
import argparse
import os
import re
import subprocess
import sys

# Match cast of literal PS1 scratchpad pointer: (TYPE *)0x1F80XXXX or (TYPE(*)[N])0x1F80XXXX
RE_SCRATCH_CAST = re.compile(r'(\([^()\n;]*(?:\(\s*\*\s*\)\s*\[[^\]]*\]|\*)\s*\))\s*0x1[Ff]80([0-9A-Fa-f]{4})\b')
# Match cast of literal PS1 RAM pointer: (TYPE *)0x80XXXXXX or (TYPE(*)[N])0x80XXXXXX (0x80010000..0x801FFFFF)
RE_RAM_CAST = re.compile(r'(\([^()\n;]*(?:\(\s*\*\s*\)\s*\[[^\]]*\]|\*)\s*\))\s*0x80([01][0-9A-Fa-f]{5})\b')
# Match cast of literal PS1 kernel ToT pointer: (TCB **)0x100 or (TCBH **)0x100
RE_TOT_CAST = re.compile(r'(\(\s*TCBH?\s*\*\*\s*\))\s*0x100\b')
# Match main.c's exception_handler prim buffer expression: (POLY_FT4 *)(0x801B8000 + ...)
RE_PRIM_EXPR = re.compile(r'\(POLY_FT4\s*\*\)\s*\(\s*0x801[Bb]8000\b')
# Match cd.c's CD_COMB_DATA start and finish so loaded model/map/key chunks relocate embedded PS1 pointers
RE_CD_DEST = re.compile(r'Cd_comb_work\.u\.data\.dest\s*=\s*\(uint8\s*\*\)\s*head->arg\[0\]\s*;')
RE_CD_DATA_DONE = re.compile(r'if\s*\(\s*--Cd_comb_work\.count\s*==\s*0\s*\)\s*\{\s*Cd_head_state\s*=\s*0\s*;\s*\}')
# Match MIPS break 1024 inline asm
RE_BREAK_ASM = re.compile(r'__asm__\s+volatile\s*\(\s*"break\s+1024"\s*\)')
# Avoid shadowing newlib POSIX open/close/read/write with PS1 memory card BIOS calls
RE_MC_CALL = re.compile(r'(?<!\.)(?<!->)\b(open|close|read|write|format)\s*\(')
# Capcom's original PS1 map renderer uses (u_long *)1 as a non-NULL sentinel (safe on PS1, faults on ARM32)
RE_TAIL_ONE = re.compile(r'\btail\s*=\s*\(\s*u_long\s*\*\s*\)\s*1\s*;')
# Yield main.c's VSync spin-wait cleanly to 3DS VBlank (Vsync_wait expands to scratchpad+0x0001)
RE_VSYNC_SPIN = re.compile(r'while\s*\(\s*Vsync_count\s*<[^\n;]+\)\s*\{\s*\}')
# Stage mouth/eye cue animation reads *(sint16 *)0x00000002 on PS1 before first cue initializes pointers (all 8 cutscene stage files)
RE_STAGE_MOUTH_A = re.compile(r'\bcount\s*=\s*(D_801[0-9A-Fa-f]{5}_S)->count\s*;')
RE_STAGE_MOUTH_B = re.compile(r'\bp\s*=\s*(D_801[0-9A-Fa-f]{5}_S|\(\s*D_801[0-9A-Fa-f]{5}_V\.step\s*\))\s*;')
# Untag 24-bit masked PS1 pointers in map/HED/IDX/STG/CLUT/collision code (top byte holds flags)
RE_UNTAG_PTR = re.compile(r'(\(\s*(?:void|STG_MODEL|ST[0-9A-Fa-f]{2}_[A-Za-z0-9_]+|uint32|u_long)\s*\*\s*\))\s*\(\s*((?:[^;()]|\([^;()]*\))+?)\s*&\s*0xFFFFFF\s*\)')
RE_UNTAG_PTR_PLUS4 = re.compile(r'\(\s*u_long\s*\*\s*\)\s*\(\s*\(\s*([A-Za-z0-9_]+)\s*&\s*0xFFFFFF\s*\)\s*\+\s*4\s*\)')
RE_UNTAG_OR80 = re.compile(r'\(\s*([A-Za-z0-9_\[\]]+)\s*&\s*0xFFFFFF\s*\)\s*\|\s*0x80000000')
RE_HED_IDX_CMP = re.compile(r'\(\s*Stage_hed_tbl\[j\]\.model\s*&\s*0xFFFFFF\s*\)\s*==\s*\(\s*\(\s*uint32\s*\)\s*Stage_idx_tbl\[i\]\.ptr\s*&\s*0xFFFFFF\s*\)')
RE_HED_IDX_CMP_POST = re.compile(r'\(\s*\(\(\(\(HED_ENT\s*\*\)\(g_psx_ram\s*\+\s*0x13A000\)\)\)\[([A-Za-z0-9_]+)\]\.model\s*&\s*0xFFFFFF\)\s*==\s*\(\(uint32\)\(\(\(IDX_ENT\s*\*\)\(g_psx_ram\s*\+\s*0x15C000\)\)\)\[([A-Za-z0-9_]+)\]\.ptr\s*&\s*0xFFFFFF\)\)')
RE_HED_MODEL_POST = re.compile(r'\(\s*STG_MODEL\s*\*\s*\)\s*\(\s*\(\(\(HED_ENT\s*\*\)\(g_psx_ram\s*\+\s*0x13A000\)\)\)\[([A-Za-z0-9_]+)\]\.model\s*&\s*0xFFFFFF\s*\)')
RE_IDX_U18_POST = re.compile(r'\(\s*uint32\s*\*\s*\)\s*\(\s*\(uint32\)\(\(\(IDX_ENT\s*\*\)\(g_psx_ram\s*\+\s*0x15C000\)\)\)\[([A-Za-z0-9_]+)\]\.ptr->unk18\s*&\s*0xFFFFFF\s*\)')
RE_UNTAG_IDX_U18 = re.compile(r'\(\s*uint32\s*\*\s*\)\s*\(\s*\(\s*uint32\s*\)\s*([A-Za-z0-9_\[\].>-]+->unk18)\s*&\s*0xFFFFFF\s*\)')
# 3DS QoL: allow START to skip cutscenes even on a first playthrough
RE_CUTSCENE_SKIP = re.compile(r'if\s*\(\s*Game_work\.unk05A\s*!=\s*0\s*\|\|\s*Sce_flag_test\s*\(\s*Scene_work\.id_01\s*\+\s*0x380\s*\)\s*!=\s*0\s*\)')
# Guard prim_mesh_tri_draw / prim_mesh_quad_draw against reading tri->idx / quad->idx when count == 0
RE_PRIM_TRI_GUARD = re.compile(r'tri\s*=\s*m->tri\s*;\s*n\s*=\s*m->n_tri\s*;')
RE_PRIM_QUAD_GUARD = re.compile(r'quad\s*=\s*m->quad\s*;\s*n\s*=\s*m->n_quad\s*;')
# game.c calls D_80089820[D_800988F8->id]() relying on MIPS $a0 still holding D_800988F8; pass it explicitly on ARM32
RE_SHL_CALL = re.compile(r'D_80089820\s*\[\s*D_800988F8->id\s*\]\s*\(\s*\)')
# Native 400x240 widescreen: widen 3D map quad screen-space X culling in code_8001F828.c
RE_WIDE_VX = re.compile(r'\((x[0-3]\s*=\s*\(\(\(DVECTOR \*\)\(g_psx_scratchpad \+ 0x0160\)\)\)\[[0-3]\]\.vx)\)\s*<\s*0x140U')
RE_WIDE_MID_LT = re.compile(r'\(uint32\)\(\(\(sint16\)x0 \+ \(sint16\)x3\) >> 1\)\s*<\s*0x140U')
RE_WIDE_MID_GE = re.compile(r'\(uint32\)\(\(\(sint16\)x1 \+ \(sint16\)x2\) >> 1\)\s*>=\s*0x140U')
# Widen 2D tiled scrolling backdrops (Load Data / menus in code_8001F828.c, Pause/Option subscreen in sub_scrn.c)
RE_WIDE_TILE_MODE = re.compile(r'p\[1\]\s*=\s*m->tpage_2A\s*\|\s*\(\(m->abr_30\.b\[1\]\s*<<\s*5\)\s*\|\s*mode\)\s*;')
RE_WIDE_TILE_LOOP = re.compile(r'x\s*=\s*-\(sint16\)\(u\s*-\s*\(u\s*/\s*32\)\s*\*\s*32\)\s*;\s*for\s*\(\s*;\s*x\s*<\s*0x140\s*;\s*x\s*\+=\s*0x20\s*\)')
RE_WIDE_SUBSCRN_LOOP = re.compile(r'for\s*\(\s*y0\s*=\s*0\s*;\s*y0\s*<=\s*4\s*;\s*y0\+\+\s*\)\s*\{\s*for\s*\(\s*x0\s*=\s*0\s*;\s*x0\s*<=\s*6\s*;\s*x0\+\+\s*\)')
# 3DS QoL: Fast Text (instant reveal on non-voiced dialogue when g_3ds_fast_text is enabled)
RE_FAST_TEXT = re.compile(r'if\s*\(\s*!\s*\(\s*wp->flags_0\s*&\s*0x08000000\s*\)\s*&&\s*\(\s*wp->btn_held_B8\s*&\s*0x1000\s*\)\s*&&\s*!\s*\(\s*wp->flags_0\s*&\s*0x40000\s*\)\s*\)\s*\{\s*wp->timer_4\s*=\s*wp->unk_3F\s*>>\s*1\s*;\s*\}')
# Hit_check_all indexes (&D_80097D00)[kind] across 4 uint8 + 1 sint32 (.sdata on MIPS); GCC reorders/pads them on ARM32
RE_HIT_KIND_TBL = re.compile(r'\(\s*&\s*D_80097D00\s*\)\s*\[([^\n;]+?>>\s*13)\s*\]')
# 3DS QoL: Free-orbit camera + KH 358/2 Days touch-swipe camera hook in Camera_update (code_80037FB4.c)
RE_CAM_ORBIT = re.compile(r'cw->param\[0\]\.ang\s*=\s*func_8003A154\s*\(\s*Player_work\[0\]\.ang\.vy\s*\+\s*0x800\s*,\s*D_80097D28\s*,\s*0x200\s*\)\s*;')
# Native 400x240 widescreen corner HUD anchoring (Life Gauge, Weapon Gauge, Minimap Radar in code_8005C258.c)
RE_HUD_LIFE_X = re.compile(r'\bx\s*=\s*8\s*;\s*y\s*=\s*136\s*;')
RE_HUD_WPN_X  = re.compile(r'\bx\s*=\s*280\s*;\s*y\s*=\s*190\s*;')
RE_HUD_MAP_X  = re.compile(r'\bD_80098014\s*=\s*8\s*;\s*D_80098018\s*=\s*0x60\s*;')
# New 3DS 60 FPS interpolated mid-frame render hook inside game.c:game_frame_exec() & code_80037FB4.c
RE_INTERP60_HOOK = re.compile(r'\bfunc_8005DCB4\s*\(\s*\)\s*;\s*Map_draw\s*\(\s*\)\s*;')
RE_INTERP60_CAM  = re.compile(r'\bD_80098678\s*=\s*\*pos\s*;')


def guard_gate_effects(text):
    # Each effect belongs to one timed phase. Keep fade, camera and player
    # changes running even when there isn't a free slot for a visual effect.
    begin = text.index('void func_8010282C(ST1A_ROOM_FX *wp, uint8 variant)\n{')
    end = text.index('void func_8010358C(STAGE_ROOM *wp)\n{', begin)
    body = text[begin:end]
    def edit(old, new, count=1):
        nonlocal body
        if body.count(old) != count:
            raise ValueError('Unexpected gate effect layout: ' + old)
        body = body.replace(old, new)

    # Keep failed allocations from retaining a previous occupant.
    edit('        wp->fx_A0 = ep;\n', '')
    edit('ep = (STAGE_FX *)func_80031618();',
         'ep = (STAGE_FX *)func_80031618(); wp->fx_A0 = ep;')
    edit('Scene_obj_ent_open(&D_8012F7A4);',
         'wp->child_24 = Scene_obj_ent_open(&D_8012F7A4);')
    for obj, field, count in [('child','routine_1 = 0',4), ('other','routine_1++',3),
                              ('wp->child_24','routine_1 = 0',3), ('wp->child_24','routine_1++',1),
                              ('wp->child_24','be_flag &= ~0x02',1), ('wp->child_24','be_flag |= 0x02',1),
                              ('wp->child_24','position.y = -0x15',1)]:
        stmt = obj + '->' + field + ';'
        edit(stmt, 'if (' + obj + ') ' + stmt, count)

    # Scene_obj_ent_open only updates Scene_work on success. Record its
    # result (including NULL) instead of keeping a previous phase's slot.
    for key in ('B8', 'E0', 'F4'):
        call = 'obj = Scene_obj_ent_open(&D_8012F7' + key + ');'
        edit(call, call + ' wp->child_28 = obj;')
    edit('obj->rotation.z = 0x140;', 'if (obj) obj->rotation.z = 0x140;')
    for angle in ('0x80', '0x800'):
        stmt = 'wp->child_28->rotation.y = ' + angle + ';'
        edit(stmt, 'if (wp->child_28) ' + stmt)
    edit('obj = Scene_obj_ent_open(&D_8012F7CC);',
         'obj = wp->child_28 ? Scene_obj_ent_open(&D_8012F7CC) : 0; '
         'wp->child_2C = obj;')
    for stmt in ('obj->u_C.b.work_0 = wp->child_28->work_id;',
                 'obj->routine_1 = 1;', 'obj->routine_1 = 2;'):
        edit(stmt, 'if (obj) ' + stmt)
    edit('obj->value_48.value = 0;', 'if (obj) obj->value_48.value = 0;', 3)
    for field, amount in [('2C','0x10'), ('28','0x30'), ('28','8')]:
        stmt = 'wp->child_' + field + '->value_48.value += ' + amount + ';'
        edit(stmt, 'if (wp->child_' + field + ') ' + stmt)
    for i in range(7):
        call = 'Scene_obj_ent_open(&D_8012F808[%d]);' % i
        edit(call, 'wp->child[%d] = ' % (i+1) + call)
    edit('slot->routine_1 = 3;', 'if (slot) slot->routine_1 = 3;')
    body, n = re.subn(r'func_800(31824|31988|31A4C)\(wp->(fx_A0|child_\w+)\);',
                      r'if (wp->\2) { \g<0> wp->\2 = 0; }', body)
    if n != 15:
        raise ValueError('Unexpected gate effect cleanup count')
    return text[:begin] + body + text[end:]


def guard_scene_effects(name, text):
    # Pool release routines compute a slot from the address before clearing
    # be_flag. An absent child owns no slot, including during scene skips.
    if name == 'code_8002E7A8.c':
        text, n = re.subn(
            r'void (?:func_80031(?:824|87C|988|A4C)|Close_(?:PL_SHL|SHL|EVE)_WORK)\(\w+ \*wp\)\n\{',
            r'\g<0>\n    if (!wp) return;', text)
        if n != 7:
            raise ValueError('Unexpected pool release functions')
        return text

    # Guard only the effect setup. The parent must keep ticking and expiring
    # even if the effects pool stays full for its entire lifetime.
    def wrap(first, last, count=1):
        nonlocal text
        var = first.split()[0]
        pattern = re.escape(first) + r'(?=\n +'+var+r'->be_flag)(.*?)' + re.escape(last)
        def protect(m):
            return first + ' if (' + var + ') {' + m[1] + last + ' }'
        text, n = re.subn(pattern, protect, text, flags=re.S)
        if n != count:
            raise ValueError('Unexpected effect setup in ' + name)

    ep = 'ep = (STAGE_FX *)func_80031618();'
    if name == 'stcom35.c':
        wrap('fx = func_80031618();', 'fx->routine_3 = 0xF0;\n        }')
    elif name == 'r3_st00_1216C.c':
        wrap('ep = func_80031618();', 'ep->routine_3 = 0x18;')
        wrap(ep, 'ep->x_2C.value = ep->w_24 << 8;')
    elif name == 'r3_st07.c':
        wrap(ep, 'ep->flags |= 0x20;')
        wrap('fx = (STAGE_FX *)func_80031618();', 'fx->flags |= 0x20;', 2)
        text = text.replace('if (*child->anim_98 == 9)',
                            'if (child && child->anim_98 && *child->anim_98 == 9)')
    elif name == 'r3_st00.c':
        wrap(ep, 'ep->z_20 = 0xDF0;')
        wrap(ep, 'ep->z_20 = 0xE00;')
        call = 'obj = Scene_obj_ent_open(&D_8011AE0C[i]);'
        if text.count(call) != 1:
            raise ValueError('Unexpected tutorial group')
        text = text.replace(call, call + ' if (!obj) continue;')
        text = text.replace('obj = wp->child_24;\n        '+ep,
                            'obj = wp->child_24; if (!obj) return;\n        '+ep)

    # Timed actors are optional in these scripts. Limit this to standalone
    # writes, keeping camera changes and frame counters outside the guards.
    aliases = {'r3_st00.c': 'child', 'r3_st07.c': r'child|other|obj|temp_v1(?:_\d+)?',
               'r3_st06_3438.c': 'child'}
    if name in aliases:
        actor = r'wp->child_[0-9A-F]+|' + aliases[name]
        def guarded(m):
            refs = list(dict.fromkeys(re.findall(r'\b(' + actor + r')->', m[2])))
            return m[1] + '{ if (' + ' && '.join(refs) + ') ' + m[2] + ' }'
        text = re.sub(r'^( +)((?:' + actor + r')->[^;\n]+;)$', guarded, text, flags=re.M)
    return text


def guard_actor_groups(name, text):
    """Keep required pairs together and allow independent effects to fail."""
    def edit(old, new, count=1):
        nonlocal text
        if text.count(old) != count:
            raise ValueError("Unexpected spawn layout in " + name + ": " + old)
        text = text.replace(old, new)

    if name == 'r3_st04.c':
        # Followers copy their starting position from the lead actor.
        edit('ep->value_C4 = lead->position;',
             'if (ep && lead) ep->value_C4 = lead->position;', 2)
    elif name == 'r3_st0f.c':
        call = 'slot = func_8001EB98(D_80106144);'
        edit(call, call + ' if (!slot) return 1;')
    elif name == 'r3_st06_6618.c':
        call = 'obj = Scene_obj_ent_open(D_80124434[i]);'
        edit(call + '\n        } while (0);\n        obj->flags',
             call + '\n        } while (0);\n        if (obj) obj->flags')
    elif name == 'r3_st05_5E2C.c':
        # Both entries are pool 0x60. Do not commit quest flags or leave
        # half of the pair running when the second shell slot is unavailable.
        call = 'obj->u_B8.part = func_8001EB98(&D_8013232C[1]);'
        edit(call, 'if (!obj) return 1;\n                ' + call +
             '\n                if (!obj->u_B8.part) { Close_SHL_WORK(obj); return 1; }')
    elif name == 'r3_st05_24E28.c':
        # These four visual spawns are independent of the completion effect.
        for index, var, last, count in [
            (0, 'obj', 'obj->value_44.words.integer = -0xC0;', 2),
            (1, 'mark', 'mark->work_3 = (uint8)wp->rotation.y >> 6;', 1),
            (2, 'obj', 'Obj_pos_set(obj, 0, 0, -0xC80);', 1),
        ]:
            call = f'{var} = func_8001EB98(&D_80132354[{index}]);'
            edit(call, call + ' if (' + var + ') {', count)
            edit(last, last + ' }', count)
    elif name == 'r3_st05_11898.c':
        # Walker init only changes routine/flags before requesting its child.
        # Keep the parent and retry before animation or collision uses it.
        call = 'D_801313DC[0](wp);'
        edit(call, call + ' if (!wp->ctl.part_34) return;')
        anchor = 'ctl->part_34->u_C.b.work_1 = wp->work_id;\n    }\n    else\n    {\n        '
        edit(anchor + 'func_80031824(wp);', anchor + 'wp->routine_0 = 0;')
        for i in range(3):
            line = f'D_801380A0[{i}]->u_E.b.work_3 |= 1;'
            edit(line, f'if (D_801380A0[{i}]) ' + line)
        turn = 'turn = Muku(&wp->position, &D_801380A0[wp->u_C.b.work_1]->position,'
        edit(turn, 'if ((unsigned)wp->u_C.b.work_1 >= 3 || !D_801380A0[wp->u_C.b.work_1]) break;\n            ' + turn, 2)
    elif name == 'r3_st05_13E6C.c':
        # Delay only the team manoeuvre until all three pairs are present.
        check = 'if (D_80138078 == 0 && D_80138020 != '
        edit(check, 'if (D_801380A0[0] && D_801380A0[1] && D_801380A0[2] && '
             'D_801380B8[0] && D_801380B8[1] && D_801380B8[2] && D_80138078 == 0 && D_80138020 != ')
    return text


def guard_stage_spawns(name, text):
    text = guard_actor_groups(name, text)
    if name == 'r3_st02.c':
        # Flight shots share five actors and an optional effect. Missing
        # actors must not stop the camera, timers, fade or landing transition.
        start = text.index('void func_80100450(STAGE_ROOM *wp)\n{')
        end = text.index('void func_80101B2C(STAGE_ROOM *wp)\n{', start)
        actor = r'child|other|temp_[a-z0-9_]+|var_a1|D_8010A5D4|wp->child_\w+'
        body, writes = re.subn(
            r'^( +)((?:\*\(sint8 \*\)&)?(' + actor + r')->[^;\n]+;)$',
            r'\1if (\3) \2', text[start:end], flags=re.M)
        body, calls = re.subn(r'func_80105(?:724|884)\(wp->child_30, [^;]+;',
                              r'if (wp->child_30) \g<0>', body)
        init = 'fx = (STAGE_FX *)func_80031618();'
        save = '        D_8010A5D4 = (STAGE_OBJ *)fx;\n'
        setup = text[end:text.index('void func_80101C80(STAGE_ROOM *wp)\n{', end)]
        if (writes, calls, setup.count(init), setup.count(save)) != (150, 11, 1, 1):
            raise ValueError('Unexpected flight actor layout')
        tail = text[end + len(setup):]
        setup = setup.replace(save, '').replace(init, init + ' D_8010A5D4 = (STAGE_OBJ *)fx;')
        return text[:start] + body + setup + tail
    if name == 'r3_st15.c':
        # The ending alternates two sets of actors. Preserve camera changes
        # and the final fade if any individual actor could not be spawned.
        begin = text.index('void func_8010031C(STAGE_ROOM_WORK *wp)\n{')
        end = text.index('void func_801008BC(STAGE_ROOM_WORK *wp)\n{', begin)
        body, n = re.subn(r'^( +)((child|object|other)->[^;\n]+;)$',
                          r'\1if (\3) \2', text[begin:end], flags=re.M)
        if n != 63:
            raise ValueError('Unexpected ST15 ending actor layout')
        return text[:begin] + body + text[end:]
    if name == 'r3_st1a_CBC.c':
        return guard_gate_effects(text)
    if name == 'r3_st00.c':
        # The event pool is shared. Skip only the missing optional event.
        text, n = re.subn(r'ev = Open_EVE_WORK\(\);\n(        ev->be_flag = [^;]+;\n(?:        ev->\w+ = [^;]+;\n){4})',
                          r'ev = Open_EVE_WORK(); if (ev) {\n\1        }\n', text)
        if n != 3:
            raise ValueError('Unexpected tutorial event layout')
        start = text.index('void func_80100A94(STAGE_ROOM *wp)\n{')
        end = text.index('\n}', start)
        body, n = re.subn(r'(wp->child_(?:24|40|44|48))->routine_[12] = [019];',
                          r'if (\1) \g<0>', text[start:end])
        if n != 8:
            raise ValueError('Unexpected tutorial actor layout')
        text = text[:start] + body + text[end:]
    if name == 'r3_st0c.c':
        # Remain at step zero while the required owner is unavailable.
        call = 'owner = (ST0C_VIEW *)Open_SHL_WORK();'
        if text.count(call) != 1:
            raise ValueError('Unexpected stage 0C owner')
        text = text.replace(call, call + ' if (!owner) return;')
    counts = {'r3_st03.c':1, 'r3_st03_48E0.c':1, 'r3_st04_A248.c':1,
              'r3_st08_1FA4.c':1, 'r3_st0b_1234.c':1, 'r3_st0c.c':1,
              'r3_st10.c':1, 'r3_st10_A28.c':2}
    if name in counts:
        # Stage 04 uses this actor again on the very next tick. Retry the
        # initial state instead of advancing to the actor-dependent state.
        guard = r'if (!\1) return; ' if name == 'r3_st04_A248.c' else r'if (\1) '
        text, n = re.subn(r'(obj|slot) = (Scene_obj_ent_open\([^;]+;\s*)(\1->flags &= ~0x20;)',
                          r'\1 = \2' + guard + r'\3', text)
        if n != counts[name]:
            raise ValueError('Unexpected actor flag writes in ' + name)
    return text


def guard_ending_actor(text):
    # The post-Juno sequence can run without the actor in room slot 0x38.
    # Skip only that actor's updates, leaving scene timing and fades intact.
    edits = [
        ("child = wp->child_38;\n        child->be_flag &= ~0x02;",
         "child = wp->child_38;\n        if (child) child->be_flag &= ~0x02;"),
        ("child = wp->child_38;\n        child->routine_1 = 1;\n        child->routine_2 = 0;",
         "child = wp->child_38;\n        if (child) { child->routine_1 = 1; child->routine_2 = 0; }"),
        ("func_80031824(wp->child_38);", "if (wp->child_38) func_80031824(wp->child_38);"),
    ]
    for old, new in edits:
        if text.count(old) != 1:
            raise ValueError("Unexpected post-Juno actor layout")
        text = text.replace(old, new)
    return text


def guard_city_hall_scene(text):
    # Skipping the victory scene can bypass creation of some room actors.
    # Preserve the fade, flag, event and input handoff even with absent actors.
    match = re.search(r'void func_80105D20\([^;{}]*\)\s*\{.*?^\}', text, re.M | re.S)
    if not match:
        raise ValueError('Missing City Hall victory scene')
    def protect(m):
        line = m[0].strip()
        if line.startswith('func_80031824('):
            child = line[line.index('(')+1:line.index(')')]
            return f'if ({child}) {line}'
        *targets, value = line[:-1].split(' = ')
        return ' '.join('if (' + t.split('->')[0] + '->' + t.split('->')[1] +
                        ') ' + t + ' = ' + value + ';' for t in targets)
    body, count = re.subn(r'(?m)^(?: +)(?:wp->child_\w+->[^;]+|func_80031824\(wp->child_\w+\));', protect, match.group())
    if count < 20:
        raise ValueError('Unexpected City Hall actor references')
    return text[:match.start()] + body + text[match.end():]


def guard_downtown_wagon(text):
    """Retry the ST05 driver after the previous cast's deferred frees."""
    # Scene 14 replaces three actors with 12 parts while two bystanders
    # remain. Slot 17 is unavailable until the end of this frame. Reuse
    # retail's whole driver setup, without rerunning the wagon initializer.
    update = "void func_80111898(ST05_WAGON *wp)\n{"
    init = "    ctl->part_44 = func_80031418();"
    end = "        ctl->part_44->rotation = wp->rotation;\n    }"
    dispatch = "        D_80131380[0](wp);\n    }"
    cleanup = "    func_80031824(wp->value_36C);"
    if any(text.count(marker) != 1 for marker in (update, init, end, dispatch, cleanup)):
        raise ValueError("Unexpected ST05 wagon layout")
    start = text.index(init)
    stop = text.index(end, start) + len(end)
    helper = ("static void dash_spawn_driver(ST05_WAGON *wp)\n{\n"
              "    ST05_WAGON_CTL *ctl = &wp->ctl;\n" + text[start:stop] + "\n}\n\n")
    text = text[:start] + "    dash_spawn_driver(wp);" + text[stop:]
    text = text.replace(update, helper + update)
    text = text.replace(dispatch, dispatch + """
    else if (wp->routine_0 != 2 && (wp->ctl.flags_0 & 0x80) && !wp->ctl.part_44)
    {
        dash_spawn_driver(wp);
    }
    if (wp->routine_0 != 2 && (wp->ctl.flags_0 & 0x80) && !wp->ctl.part_44)
        return;""")
    return text.replace(cleanup, "    if (wp->value_36C) func_80031824(wp->value_36C);")


def guard_city_hall_partner(text):
    # City Hall units can die after their carrier has already detached.
    # Keep the slot release, counters and active mask update unconditional.
    start = text.index('other = (ST06_CRAB *)ctl->owner_0;')
    end = text.index('D_8012BAA0 &=', start)
    part = text[start:end]
    if part.count('other->ctl.owner_0 =') != 1:
        raise ValueError("Unexpected City Hall cleanup layout")
    return text[:start] + part.replace('other->ctl.owner_0 =',
        'if (other) other->ctl.owner_0 =') + text[end:]


def guard_map_visibility(text):
    # A 384-unit projection needs a 200/384 half-width at 400 pixels.
    # Round outward at both scan edges and at the per-cell radius test.
    for old, new in [
        ("cx = yaw - 0x100;", "cx = yaw - (g_3ds_widescreen ? 0x140 : 0x100);"),
        ("b = (yaw + 0x100) & 0xFFF;", "b = (yaw + (g_3ds_widescreen ? 0x140 : 0x100)) & 0xFFF;"),
        ("r = ((r * 106) >> 6) + pos->pad;",
         "r = ((r * (g_3ds_widescreen ? 134 : 106)) >> 6) + pos->pad;"),
    ]:
        if text.count(old) != 1:
            raise ValueError("Unexpected map view code: " + old)
        text = text.replace(old, new)
    # Keep the six cheap PS1 tests. Only test the actual two triangles
    # on rejection, and never resurrect quads crossing the camera plane.
    pattern = r'(?m)(^ +if \(!psx_in_wide_x[^\n]+>= 0xF0U\)\n +\{\n) +goto cull;(?=\n +\}\n +visible:)'
    def triangle(indices):
        coords = ', '.join(f'(sint16)x{i}, (sint16)(scr->sxy_60.w[{i}] >> 16)' for i in indices)
        return 'map_triangle_visible(' + coords + ', g_3ds_widescreen)'
    fallback = ('            if (!sz0 || !sz1 || !sz2 || !sz3 || (!' +
                triangle((0,1,2)) + ' && !' + triangle((1,2,3)) + ')) goto cull;')
    text, count = re.subn(pattern, lambda m: m[1] + fallback, text)
    if count != 3:
        raise ValueError(f'Expected three map quad rejection paths, got {count}')
    return text


def guard_map_tiles(text):
    # Work on definitions only. Missing near tiles must not drop the queue.
    for name, stop, count in [('map_tile_draw', 'return', 3),
                              ('map_tile_queue_draw', 'continue', 1)]:
        match = re.search(r'void ' + name + r'\([^;{}]*\)\s*\{.*?^\}', text, re.M | re.S)
        if not match:
            raise ValueError('Missing map tile definition: ' + name)
        body = match.group().replace('((id << 24) < 0)', '(id & 0x80u)')
        body, n = re.subn(r'data = \(uint8 \*\)model->lod\[\d\];',
                          rf'if (!psx_stage_span(model, sizeof(*model))) {stop}; '
                          rf'\g<0> if (!psx_stage_span(data, 16)) {stop};', body)
        if n != count:
            raise ValueError('Unexpected LOD count in ' + name)
        text = text[:match.start()] + body + text[match.end():]
    # A culled first face leaves no packet for a linked face. Give the
    # visible face its own depth bucket instead of writing through NULL.
    for name in ('tile_model_draw', 'tile_model_draw_split'):
        match = re.search(r'void ' + name + r'\([^;{}]*\)\s*\{.*?^\}', text, re.M | re.S)
        if not match or match.group().count('flags = face[-1];') != 1 or 'u_long *tail;' not in match.group():
            raise ValueError('Unexpected linked face layout in ' + name)
        body = match.group().replace('u_long *tail;', 'u_long *tail = 0;')
        body = body.replace('flags = face[-1];', 'flags = face[-1]; if (!tail) flags &= ~(1u << 28);')
        text = text[:match.start()] + body + text[match.end():]
    # Both block passes advance bits and b at the bottom of the loop.
    # Guard the body instead of continuing past those increments.
    model = 'model = (STG_MODEL *)psx_untag24((uint32_t)(b->model));'
    dispatch = 'Map_block_draw_tbl[kind][(uint32)lod >> 31]'
    if text.count(model) != 2 or text.count(dispatch) != 2:
        raise ValueError('Unexpected map block draw layout')
    text = text.replace(model, model + ' if (psx_stage_span(model, sizeof(*model))) {')
    text, n = re.subn(re.escape(dispatch) + r'[^;]+;',
                      r'if (psx_stage_span((void *)psx_untag24((uint32_t)lod), 4)) \g<0> }',
                      text)
    if n != 2:
        raise ValueError('Missing map block dispatch')
    # The visibility masks contain 64 words, one bit per block.
    text, n = re.subn(r'pos->vy = [^;]+\[id\]\.pos\.vy;',
                      r'if (id >= 0x800) return; \g<0>', text)
    if n != 1:
        raise ValueError('Unexpected map cell lookup')
    return text


def rewrite_psx_literals(src_text):
    def repl_scratch(m):
        cast, off = m.group(1), m.group(2)
        return f"({cast}(g_psx_scratchpad + 0x{off}))"

    def repl_ram(m):
        cast, off_hex = m.group(1), m.group(2)
        off = int(off_hex, 16)
        if off < 0x010000:
            return m.group(0)
        return f"({cast}(g_psx_ram + 0x{off_hex}))"

    out = RE_SCRATCH_CAST.sub(repl_scratch, src_text)
    out = RE_RAM_CAST.sub(repl_ram, out)
    out = RE_TOT_CAST.sub(r'(\1(g_psx_kernel_tot + 0x100))', out)
    out = RE_PRIM_EXPR.sub('(POLY_FT4 *)((uintptr_t)g_psx_ram + 0x1B8000', out)
    # Stage 19 bank 2 has an extra 512-byte VAG table beyond the PS1 tone slot.
    if 'Cd_comb_work.u.vab.slot = head->arg[0];' in out:
        out = out.replace('Cd_comb_work.u.vab.slot = head->arg[0];',
                          'psx_bank_begin(head->arg[0],head->arg[3],head->size,head->count,head->arg[2]); '
                          'Cd_comb_work.u.vab.slot = head->arg[0];')
        out, count = re.subn(r'Cd_comb_work\.u\.vab\.dest = [^;]*head->arg\[0\] \* 0x1820;',
                             'Cd_comb_work.u.vab.dest = psx_bank_header;', out)
        assert count == 1
        out, count = re.subn(r'= SsVabOpenHeadSticky\(\s*[^,]+, Cd_comb_work.u.vab.slot, Cd_comb_work.u.vab.sbaddr\);',
                             '= psx_bank_open(Cd_comb_work.u.vab.slot, Cd_comb_work.u.vab.sbaddr);', out)
        assert count == 1
        out = out.replace('if (SsVabTransBodyPartly(', 'if (psx_bank_transfer(')
    out = RE_CD_DEST.sub('psx_comb_data_begin((uint32_t)head->arg[0], (uint32_t)head->size); Cd_comb_work.u.data.dest = (uint8 *)psx_translate_ptr((uint32_t)head->arg[0]);', out)
    out = RE_CD_DATA_DONE.sub('if (--Cd_comb_work.count == 0) { psx_comb_data_finish(); Cd_head_state = 0; }', out, count=1)
    out = RE_BREAK_ASM.sub('psx_debug_break()', out)
    out = RE_MC_CALL.sub(r'psx_mc_\1(', out)
    # Return SD flush, verification and rename failures to the game's card UI.
    for op, error in [('write', -1), ('read', 3)]:
        pattern = rf'if \(psx_mc_{op}\(fd, buf, size\) == -1\)\s*\{{\s*return {error};\s*\}}\s*psx_mc_close\(fd\);'
        out = re.sub(pattern, f'if (psx_mc_{op}(fd, buf, size) == -1) {{ psx_mc_close(fd); return {error}; }} '
                              f'if (psx_mc_close(fd) == -1) return {error};', out)
    # Enter a requested category only after the game's normal START transition,
    # snapshot and sound setup. The original sub-screen owns all item mutations.
    if 'wp->routine_1 += Sub_screen_task();' in out:
        out = out.replace('wp->routine_1 += Sub_screen_task();',
            '{ extern int psx_touch_submenu(void); int category = psx_touch_submenu(); '
            'if (category && Sub_screen_work.routine_0 == 0) { '
            '*(uint32 *)&Sub_screen_work.routine_0 = category; } '
            'wp->routine_1 += Sub_screen_task(); }')
    out = out.replace('Pad_update(&Joy1);', '{ extern void psx_pad_poll(void); psx_pad_poll(); } Pad_update(&Joy1);')
    out = RE_TAIL_ONE.sub('{ static u_long _psx_dummy_tail = 0; tail = &_psx_dummy_tail; }', out)
    out = RE_VSYNC_SPIN.sub(lambda m: m.group(0)[:-1] + ' extern void psx_vsync_wait_step(void); psx_vsync_wait_step(); }', out)
    out = RE_STAGE_MOUTH_A.sub(r'if (!\1) { static STAGE_MOUTH _zm[2] = {{0, 0}, {0, -1}}; \1 = _zm; } count = \1->count;', out)
    out = RE_STAGE_MOUTH_B.sub(r'if (!\1) { static STAGE_MOUTH _zm[2] = {{0, 0}, {0, -1}}; \1 = _zm; } p = \1;', out)
    out = RE_HED_IDX_CMP_POST.sub(r'(psx_untag24((uint32_t)((((HED_ENT *)(g_psx_ram + 0x13A000)))[\1].model)) == psx_untag24((uint32_t)((((IDX_ENT *)(g_psx_ram + 0x15C000)))[\2].ptr)))', out)
    out = RE_HED_MODEL_POST.sub(r'(STG_MODEL *)psx_untag24((uint32_t)((((HED_ENT *)(g_psx_ram + 0x13A000)))[\1].model))', out)
    out = RE_IDX_U18_POST.sub(r'(uint32 *)psx_untag24((uint32_t)((((IDX_ENT *)(g_psx_ram + 0x15C000)))[\1].ptr->unk18))', out)
    out = RE_UNTAG_IDX_U18.sub(r'(uint32 *)psx_untag24((uint32_t)(\1))', out)
    out = RE_UNTAG_PTR_PLUS4.sub(r'(u_long *)(psx_untag24((uint32_t)(\1)) + 4)', out)
    out = RE_UNTAG_PTR.sub(r'\1psx_untag24((uint32_t)(\2))', out)
    out = RE_UNTAG_OR80.sub(r'psx_untag24((uint32_t)(\1))', out)
    out = RE_HED_IDX_CMP.sub('psx_untag24(Stage_hed_tbl[j].model) == psx_untag24((uint32_t)Stage_idx_tbl[i].ptr)', out)
    # Subtitle marker in the high bit of a CD_FILE sector. The native
    # debug reset already clears D_800987B0 at the original reset site.
    if 'void Cd_read_start_ring(sint32 file)\n{' in out:
        out = out.replace('void Cd_read_start_ring(sint32 file)\n{',
            'void Cd_read_start_ring(sint32 file)\n{ extern void psx_language_ring(int); psx_language_ring(file);')
    out = RE_CUTSCENE_SKIP.sub('if (1)', out)
    out = re.sub(r'(sint32 func_8001DE84\(void\)\s*\{[^}]*?)(return 1;)',
                 r'\1{ extern void psx_interp60_reset(void); psx_interp60_reset(); } \2', out)
    out = RE_PRIM_TRI_GUARD.sub('tri = m->tri; n = m->n_tri; if (n == 0 || !tri) return;', out)
    out = RE_PRIM_QUAD_GUARD.sub('quad = m->quad; n = m->n_quad; if (n == 0 || !quad) return;', out)
    out = RE_SHL_CALL.sub('((void (*)(void *))D_80089820[D_800988F8->id])(D_800988F8)', out)
    out = RE_WIDE_VX.sub(r'psx_in_wide_x((\1))', out)
    out = RE_WIDE_MID_LT.sub('psx_in_wide_x((uint16_t)(((sint16)x0 + (sint16)x3) >> 1))', out)
    out = RE_WIDE_MID_GE.sub('!psx_in_wide_x((uint16_t)(((sint16)x1 + (sint16)x2) >> 1))', out)
    out = RE_WIDE_TILE_MODE.sub(
        'p[1] = m->tpage_2A | ((m->abr_30.b[1] << 5) | mode) | '
        '((g_3ds_widescreen && m->wrap_x_24 <= 10 && m->flags_1 != 0 && m->pos_C.x == 0) ? 0x8000u : 0u);',
        out
    )
    out = RE_WIDE_TILE_LOOP.sub(
        'x = -(sint16)(u - (u / 32) * 32); '
        'if (g_3ds_widescreen && !(t <= 10 && m->flags_1 != 0 && u == 0)) { x -= 64; col = (col + t * 2 - 2) % t; } '
        'for (; x < ((g_3ds_widescreen && !(t <= 10 && m->flags_1 != 0 && u == 0)) ? 0x180 : 0x140); x += 0x20)',
        out
    )
    out = RE_WIDE_SUBSCRN_LOOP.sub(
        'for (y0 = 0; y0 <= 4; y0++) { for (x0 = (g_3ds_widescreen ? -1 : 0); x0 <= 6; x0++)',
        out
    )
    out = RE_FAST_TEXT.sub(
        'if (g_3ds_fast_text && !(wp->flags_0 & 0x40000)) { wp->timer_4 = 0; } '
        'else if (!(wp->flags_0 & 0x08000000) && (wp->btn_held_B8 & 0x1000) && !(wp->flags_0 & 0x40000)) { wp->timer_4 = wp->unk_3F >> 1; }',
        out
    )
    out = RE_HIT_KIND_TBL.sub(r'psx_hit_kind_mask(\1)', out)
    out = RE_CAM_ORBIT.sub('cw->param[0].ang = psx_camera_orbit_yaw(cw->param[0].ang, Player_work[0].ang.vy + 0x800, D_80097D28);', out)
    out = RE_HUD_LIFE_X.sub('x = g_3ds_widescreen ? -30 : 8; y = 136;', out)
    out = RE_HUD_WPN_X.sub('x = g_3ds_widescreen ? 318 : 280; y = 190;', out)
    out = RE_HUD_MAP_X.sub('D_80098014 = g_3ds_widescreen ? -30 : 8; D_80098018 = 0x60;', out)
    out = RE_INTERP60_HOOK.sub('func_8005DCB4(); { extern void psx_interp60_midframe(void); psx_interp60_midframe(); } Map_draw();', out)
    out = RE_INTERP60_CAM.sub('{ extern void psx_interp60_record_cam(const void *pos, int dist, int ang_y, int ang_x); psx_interp60_record_cam(pos, dist, ang_y, ang_x); } D_80098678 = *pos;', out)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gcc", required=True)
    ap.add_argument("--decomp", required=True)
    ap.add_argument("--shim-inc", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--extra-inc", action="append", default=[])
    ap.add_argument("--define", action="append", default=[])
    ap.add_argument("--opt", default="-O2")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    pre_h = os.path.join(args.shim_inc, "decomp_pre.h")

    common_flags = [
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        args.opt, "-fno-strict-aliasing", "-fno-toplevel-reorder", "-std=gnu89", "-w",
        "-Wno-implicit-function-declaration", "-Wno-implicit-int", "-Wno-int-conversion",
        "-DM2CTX=1", "-DNON_MATCHING=1", "-D__3DS__", "-DMML_DECOMP_PORT=1",
    ]
    for d in args.define:
        common_flags.append(f"-D{d}")

    inc_flags = [
        "-include", pre_h,
        f"-I{args.shim_inc}",
        f"-I{args.decomp}/include",
        f"-I{args.decomp}/include/psyq",
        f"-I{args.decomp}/include/rock_neo.exe",
        f"-I{args.decomp}/src",
    ]
    for ei in args.extra_inc:
        inc_flags.append(f"-I{ei}")

    # Step 1: preprocess
    pp_cmd = [args.gcc, "-E"] + common_flags + inc_flags + [args.src]
    pp = subprocess.run(pp_cmd, capture_output=True, text=True)
    if pp.returncode != 0:
        sys.stderr.write(pp.stderr)
        sys.exit(pp.returncode)

    # Step 2: rewrite PS1 literal casts
    rewritten = guard_stage_spawns(os.path.basename(args.src), rewrite_psx_literals(pp.stdout))
    if os.path.basename(args.src) in ("r3_st09_5658.c", "r3_st1d_7788.c"):
        # Only slots [0, i) were allocated when the next effect failed.
        cleanup = "while (i == 0)\n                {\n                    i--;\n                    func_80031988(((STAGE_OBJ **)&ext->effect_50)[i]);"
        if rewritten.count(cleanup) != 1:
            raise ValueError("Unexpected effect allocation cleanup")
        rewritten = rewritten.replace(cleanup, cleanup.replace("i == 0", "i > 0"))
    if os.path.basename(args.src) == "scene.c":
        # Allocation failure leaves the previous scene slot unchanged. Never
        # register that stale slot for cleanup or dereference a failed spawn.
        edits = [
            # Keep the current camera position until its target is present.
            # Still submit the view and update its aim on every frame.
            ("obj = Scene_work.obj_24[cp->obj_09];",
             "obj = cp->obj_09 < sizeof(Scene_work.obj_24)/sizeof(Scene_work.obj_24[0]) "
             "? Scene_work.obj_24[cp->obj_09] : 0; if (obj) {"),
            ("cp->pos_10.vz = obj->pos_l.vz + cp->ofs_B0.vz;",
             "cp->pos_10.vz = obj->pos_l.vz + cp->ofs_B0.vz; }"),
            ("index = list->ents[n].index_00;",
             "if ((unsigned)n >= (unsigned)list->count) return; index = list->ents[n].index_00;"),
            ("saved = Scene_work.obj_24[ent->index_00];",
             "if ((unsigned)ent->index_00 >= 16) return 0; saved = Scene_work.obj_24[ent->index_00];"),
            ("mp = scene_obj_open(ent->index_00,",
             "if ((unsigned)ent->index_00 >= 16) return 0; mp = scene_obj_open(ent->index_00,"),
            ("Scene_obj_ent_open(&list->ents[i]);",
             "if (!Scene_obj_ent_open(&list->ents[i])) continue;"),
            ("Scene_obj_ent_open(&list->ents[n]);",
             "if (!Scene_obj_ent_open(&list->ents[n])) return;"),
            ("obj = Scene_obj_ent_open(ent);\n    obj->flags &= ~0x20;",
             "obj = Scene_obj_ent_open(ent);\n    if (obj) obj->flags &= ~0x20;"),
        ]
        for old, new in edits:
            if rewritten.count(old) != 1:
                raise ValueError("Unexpected scene spawn layout")
            rewritten = rewritten.replace(old, new)
    if os.path.basename(args.src) == "stcom36.c":
        # Shared room spawner in stages 03-05. Match scene.c's actual return
        # type. A failed allocation leaves Scene_work's previous slot intact.
        edits = [
            ("void Scene_obj_ent_open(STCOM36_SPAWN *entry);",
             "void *Scene_obj_ent_open(STCOM36_SPAWN *entry);"),
            ("Scene_obj_ent_open(&r->list[i]);",
             "if ((unsigned)index >= 32) continue; "
             "if (!Scene_obj_ent_open(&r->list[i])) { "
             "if (!(stcom36_D_0000 & (0x80000000u >> index))) stcom36_E2_0000[index] = 0; "
             "continue; }"),
        ]
        for old, new in edits:
            if rewritten.count(old) != 1:
                raise ValueError("Unexpected shared room object layout")
            rewritten = rewritten.replace(old, new)
    if os.path.basename(args.src) == "sound.c":
        # The flight can leave a stage with no music list. Treat this like
        # a changed track so the normal fade and destination setup still run.
        check = "if (list[Game_work.area_no] != id)"
        if rewritten.count(check) != 1:
            raise ValueError("Unexpected Sound_stage_check layout")
        rewritten = rewritten.replace(check, "if (!list || list[Game_work.area_no] != id)")
    if os.path.basename(args.src) == "code_8001F828.c":
        rewritten = guard_map_visibility(guard_map_tiles(rewritten))
    if os.path.basename(args.src) == "r3_st05_11898.c":
        rewritten = guard_downtown_wagon(rewritten)
    if os.path.basename(args.src) == "r3_st06_194D8.c":
        rewritten = guard_city_hall_partner(rewritten)
    if os.path.basename(args.src) == "r3_st06_5D20.c":
        rewritten = guard_city_hall_scene(rewritten)
    if os.path.basename(args.src) == "r3_st1b_E5C.c":
        rewritten = guard_ending_actor(rewritten)
    rewritten = guard_scene_effects(os.path.basename(args.src), rewritten)
    i_path = args.out + ".i"
    with open(i_path, "w") as f:
        f.write(rewritten)

    # Step 3: compile rewritten translation unit
    cc_cmd = [args.gcc, "-c", "-x", "cpp-output"] + common_flags + [i_path, "-o", args.out]
    cc = subprocess.run(cc_cmd, capture_output=True, text=True)
    if cc.returncode != 0:
        sys.stderr.write(cc.stderr)
        sys.exit(cc.returncode)


if __name__ == "__main__":
    main()
