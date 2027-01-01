#!/usr/bin/env python3
"""Build BlackhawkGT/Elysium (PS1 Mega Man Legends 2 decomp) for Nintendo 3DS (ARMv6k / devkitARM).

Incremental object cache lives in /tmp/elysium-3ds-build/ so once the 1,837 game C files
compile once, subsequent shim/renderer/UI rebuilds finish in ~3 seconds.
"""
import argparse
import concurrent.futures
import glob
import os
import subprocess
import sys

DKP = os.environ.get("DEVKITPRO", "/opt/devkitpro")
GCC = f"{DKP}/devkitARM/bin/arm-none-eabi-gcc"
GXX = f"{DKP}/devkitARM/bin/arm-none-eabi-g++"
AR  = f"{DKP}/devkitARM/bin/arm-none-eabi-ar"
PICASSO = f"{DKP}/tools/bin/picasso"
TOOL_3DSX = f"{DKP}/tools/bin/3dsxtool"
TOOL_SMDH = f"{DKP}/tools/bin/smdhtool"
LIBCTRU_INC = f"{DKP}/libctru/include"
LIBCTRU_LIB = f"{DKP}/libctru/lib"

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

GAME_CODE_LEFT_OUT = {
    "src/audio/audio_note_events.c",
    "src/audio/audio_sequence_apply.c",
    "src/audio/audio_sequence_apply_data.c",
    "src/audio/audio_sequence_commands.c",
    "src/audio/audio_sequence_events.c",
    "src/audio/audio_sequence_levels.c",
    "src/audio/audio_sequence_lookup.c",
    "src/audio/audio_sequence_meta.c",
    "src/audio/audio_sequence_meta_data.c",
    "src/audio/audio_stream_start.c",
    "src/audio/audio_timer.c",
    "src/main/audio_stream_requests.c",
    "src/main/audio_stream_sector_reads.c",
    "src/main/disc_buffered_sectors.c",
    "src/main/disc_callbacks.c",
    "src/main/disc_command_wrappers.c",
    "src/main/disc_control_wait.c",
    "src/main/disc_decode_sectors.c",
    "src/main/disc_fade_callback.c",
    "src/main/disc_file_requests.c",
    "src/main/disc_files.c",
    "src/main/disc_flags.c",
    "src/main/disc_image_blocks.c",
    "src/main/disc_image_sectors.c",
    "src/main/disc_initialization.c",
    "src/main/disc_job_completion.c",
    "src/main/disc_music_copy.c",
    "src/main/disc_music_job_sectors.c",
    "src/main/disc_music_jobs.c",
    "src/main/disc_music_sectors.c",
    "src/main/disc_payload_copy.c",
    "src/main/disc_position.c",
    "src/main/disc_position_callback.c",
    "src/main/disc_queue.c",
    "src/main/disc_queue_dispatch.c",
    "src/main/disc_queue_maintenance.c",
    "src/main/disc_queue_state.c",
    "src/main/disc_read_callback.c",
    "src/main/disc_read_error.c",
    "src/main/disc_read_state.c",
    "src/main/disc_request_queue_shift.c",
    "src/main/disc_request_resume.c",
    "src/main/disc_requests.c",
    "src/main/disc_restart_loop.c",
    "src/main/disc_restart_loop_data.c",
    "src/main/disc_restart_state.c",
    "src/main/disc_restart_task.c",
    "src/main/disc_sector_callbacks.c",
    "src/main/disc_sector_copy.c",
    "src/main/disc_sector_destinations.c",
    "src/main/disc_sector_memory.c",
    "src/main/disc_sector_ring.c",
    "src/main/disc_sector_ring_data.c",
    "src/main/disc_set_location.c",
    "src/main/disc_sound_jobs.c",
    "src/main/disc_sound_sectors.c",
    "src/main/disc_state_dispatch.c",
    "src/main/disc_state_dispatch_data.c",
    "src/main/disc_stream_callbacks.c",
    "src/main/disc_stream_copy.c",
    "src/main/disc_stream_state.c",
    "src/main/disc_voice_requests.c",
    "src/main/disc_voice_requests_data.c",
    "src/main/disc_voice_state.c",
    "src/main/disc_volume.c",
    "src/main/disc_volume_rise.c",
    "src/main/exception_events.c",
    "src/main/game_loop.c",
    "src/main/memory_card.c",
    "src/main/memory_card_directory.c",
    "src/main/memory_card_events.c",
    "src/main/memory_card_file_list.c",
    "src/main/memory_card_file_transfer.c",
    "src/main/memory_card_io.c",
    "src/main/memory_card_operation.c",
    "src/main/memory_card_status.c",
    "src/main/runtime_helpers.c",
    "src/main/state_words.c",
    "src/main/task_executable_loading.c",
    "src/main/thread_images.c",
    "src/system/main_thread_initialization.c",
    "src/entity/effects/pl00r01_projectiles.c",
    "src/entity/effects/pl00r01_projectiles_data.c",
}

PS1_MATH_GAME_C = [
    "src/port/ps1_library/angles.c",
    "src/port/ps1_library/geometry_settings.c",
    "src/port/ps1_library/matrices.c",
    "src/port/ps1_library/square_roots.c",
]

PS1_MATH_PLAIN_C = [
    "src/port/ps1_library/geometry_math.c",
    "src/port/ps1_library/library_math.c",
]

GAME_PLATFORM_GAME_C = [
    "src/port/game_platform/game_frame.c",
    "src/port/game_platform/game_memory.c",
    "src/port/game_platform/game_library.c",
    "src/port/game_platform/original_stack.c",
    "src/port/game_platform/stale_values.c",
    "src/port/game_platform/drawing/view_distance.c",
    "src/port/game_platform/objects.c",
    "src/port/game_platform/debug/warps.c",
    "src/port/game_platform/debug/spawning.c",
    "src/port/game_platform/trace/trace_state.c",
    "src/port/game_platform/drawing/map_view.c",
    "src/port/game_platform/drawing/widescreen.c",
    "src/port/game_platform/screens/save_list.c",
    "src/port/game_platform/files/file_tables.c",
    "src/port/game_platform/generated/file_table_lists.c",
    "src/port/game_platform/main_program_variables.c",
    "src/port/ps1_library/memory_copy_and_fill.c",
    "src/port/game_platform/drawing/vram_staging_commit.c",
    "src/port/game_platform/drawing/screen_ripple.c",
    "src/port/game_platform/sound/spare_voices.c",
    "src/port/game_platform/sound/sound_range.c",
    "src/port/game_platform/debug/tour.c",
    "src/port/game_platform/sound/sound_loading.c",
    "src/port/psp/psp_options.c",
]

GAME_PLATFORM_PLAIN_C = [
    "src/port/game_platform/generated/stage_areas.c",
    "src/port/game_platform/generated/story_visits.c",
    "src/port/game_platform/text/disc_text.c",
    "src/port/game_platform/drawing/map_tile.c",
]


def run_checked(cmd, label=""):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"FAIL {label}:\n{r.stdout}\n{r.stderr}\n")
        sys.exit(r.returncode)
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", default="/tmp/elysium-3ds-build")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--compile-game-only", action="store_true", help="Compile libmml2_game.a + core C libs only")
    ap.add_argument("--rebuild", action="store_true")
    ap.add_argument("--cia", action="store_true", help="Also package installable RockManDash2.cia")
    args = ap.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    obj_game_dir = os.path.join(args.out_dir, "obj_game")
    obj_plat_dir = os.path.join(args.out_dir, "obj_plat")
    obj_3ds_dir  = os.path.join(args.out_dir, "obj_3ds")
    for d in (obj_game_dir, obj_plat_dir, obj_3ds_dir):
        os.makedirs(d, exist_ok=True)

    arch_flags = [
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-O2", "-ffp-contract=off", "-D__3DS__", "-DMML2_REGION_US=1", "-DMML2_REGION_JP=0",
    ]
    game_prefix = os.path.join(ROOT, "src/port/game_platform/game_prefix.h")
    prefix_3ds  = os.path.join(ROOT, "3ds/include/prefix_3ds.h")
    mml2_game_flags = arch_flags + [
        "-std=gnu90",
        "-funsigned-char", "-fwrapv", "-fno-strict-aliasing",
        "-fno-delete-null-pointer-checks", "-fcommon",
        "-Wno-incompatible-pointer-types", "-Wno-error=implicit-int",
        "-fno-aggressive-loop-optimizations", "-w",
        "-include", prefix_3ds,
        "-include", game_prefix,
        f"-I{ROOT}/include",
        f"-I{ROOT}/src",
        f"-I{ROOT}/src/port",
        f"-I{ROOT}/src/port/ps1_library",
    ]
    plat_game_c_flags = arch_flags + [
        "-std=gnu11",
        "-funsigned-char", "-fwrapv", "-fno-strict-aliasing",
        "-fno-delete-null-pointer-checks", "-fcommon",
        "-Wno-incompatible-pointer-types",
        "-fno-aggressive-loop-optimizations", "-w",
        "-include", prefix_3ds,
        "-include", game_prefix,
        f"-I{ROOT}/include",
        f"-I{ROOT}/src",
        f"-I{ROOT}/src/port",
        f"-I{ROOT}/src/port/ps1_library",
        f"-I{ROOT}/3ds/include",
    ]
    plain_c_flags = arch_flags + [
        "-std=gnu11", "-fno-strict-aliasing", "-w",
        "-include", prefix_3ds,
        f"-I{ROOT}/include",
        f"-I{ROOT}/src/port",
        f"-I{ROOT}/src/port/ps1_library",
        f"-I{ROOT}/3ds/include",
    ]

    # Collect all 1,837 mml2_game C files
    all_c = sorted(glob.glob(os.path.join(ROOT, "src/**/*.c"), recursive=True))
    game_files = []
    for p in all_c:
        rel = os.path.relpath(p, ROOT).replace("\\", "/")
        if rel.startswith("src/port/") or rel in GAME_CODE_LEFT_OUT:
            continue
        game_files.append((rel, p))

    tasks = []
    game_objs = []
    for rel, abs_p in game_files:
        out_o = os.path.join(obj_game_dir, rel.replace("/", "__")[:-2] + ".o")
        game_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < os.path.getmtime(abs_p):
            tasks.append((GCC, mml2_game_flags, abs_p, out_o, rel))

    plat_objs = []
    for rel in PS1_MATH_GAME_C + GAME_PLATFORM_GAME_C:
        abs_p = os.path.join(ROOT, rel)
        out_o = os.path.join(obj_plat_dir, rel.replace("/", "__")[:-2] + ".o")
        plat_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < os.path.getmtime(abs_p):
            tasks.append((GCC, plat_game_c_flags, abs_p, out_o, rel))

    for rel in PS1_MATH_PLAIN_C + GAME_PLATFORM_PLAIN_C:
        abs_p = os.path.join(ROOT, rel)
        out_o = os.path.join(obj_plat_dir, rel.replace("/", "__")[:-2] + ".o")
        plat_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < os.path.getmtime(abs_p):
            tasks.append((GCC, plain_c_flags, abs_p, out_o, rel))

    print(f"[1/3] Compiling {len(tasks)} of {len(game_objs) + len(plat_objs)} PS1 MML2 C files for ARMv6k (jobs={args.jobs})...", flush=True)
    if tasks:
        done = [0]
        def worker(t):
            cc, flags, src, out_o, label = t
            run_checked([cc] + flags + ["-c", src, "-o", out_o], label)
            done[0] += 1
            if done[0] % 250 == 0 or done[0] == len(tasks):
                print(f"  compiled {done[0]}/{len(tasks)}...", flush=True)
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            list(ex.map(worker, tasks))

    lib_game = os.path.join(args.out_dir, "libmml2_game.a")
    lib_plat = os.path.join(args.out_dir, "libmml2_platc.a")
    if tasks or not os.path.exists(lib_game):
        print("[2/3] Archiving libmml2_game.a and libmml2_platc.a...", flush=True)
        if os.path.exists(lib_game): os.remove(lib_game)
        if os.path.exists(lib_plat): os.remove(lib_plat)
        # Batch ar in chunks of 400 to avoid command-line length limits
        for i in range(0, len(game_objs), 400):
            run_checked([AR, "rcs", lib_game] + game_objs[i:i+400], "ar/libmml2_game")
        run_checked([AR, "rcs", lib_plat] + plat_objs, "ar/libmml2_platc")
    print(f"SUCCESS: {lib_game} ({os.path.getsize(lib_game)} B), {lib_plat} ({os.path.getsize(lib_plat)} B)")

    if args.compile_game_only:
        return

    # [3/3] Compile vertex shader, upstream C++ platform/audio files, 3DS shims, and link .3dsx
    BIN2S = f"{DKP}/tools/bin/bin2s"
    shbin_p = os.path.join(args.out_dir, "psx_vshader.shbin")
    shbin_s = os.path.join(args.out_dir, "psx_vshader_shbin.s")
    shbin_h = os.path.join(args.out_dir, "psx_vshader_shbin.h")
    shbin_o = os.path.join(obj_3ds_dir, "psx_vshader_shbin.o")
    pica_src = os.path.join(ROOT, "3ds/src/psx_vshader.v.pica")
    if args.rebuild or not os.path.exists(shbin_o) or os.path.getmtime(shbin_o) < os.path.getmtime(pica_src):
        run_checked([PICASSO, "-o", shbin_p, pica_src], "picasso")
        run_checked([BIN2S, "-H", shbin_h, shbin_p], "bin2s")
        # bin2s writes assembly to stdout; capture to .s
        r = subprocess.run([BIN2S, "-H", shbin_h, shbin_p], capture_output=True, text=True, check=True)
        with open(shbin_s, "w") as f:
            f.write(r.stdout)
        run_checked([GCC, "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-c", shbin_s, "-o", shbin_o], "as/shbin")

    upstream_cpp = [
        "src/port/platform/disc_image.cpp",
        "src/port/platform/disc_container.cpp",
        "src/port/game_platform/drawing/packet_memory.cpp",
        "src/port/game_platform/files/disc_requests.cpp",
        "src/port/game_platform/files/memory_card.cpp",
        "src/port/ps1_library/sound_library.cpp",
        "src/port/game_platform/sound/game_music.cpp",
        "src/port/audio/mixer.cpp",
        "src/port/audio/music.cpp",
        "src/port/audio/reverb.cpp",
        "src/port/audio/samples.cpp",
        "src/port/audio/sound_bank.cpp",
        "src/port/audio/sound_requests.cpp",
        "src/port/audio/voice_clips.cpp",
        "src/port/audio/us_voice_clips.cpp",
        "src/port/audio/japanese_voice_clips.cpp",
        "src/port/audio/xa_decoder.cpp",
    ]
    shim_c = [
        "3ds/src/tasks_3ds.c",
        "3ds/src/stubs_3ds.c",
    ]
    shim_s = [
        "3ds/src/ctx_switch.S",
    ]
    shim_cpp = [
        "3ds/src/botui_3ds.cpp",
        "3ds/src/gpu_3ds.cpp",
        "3ds/src/disc_3ds.cpp",
        "3ds/src/snd_3ds.cpp",
        "3ds/src/pad_3ds.cpp",
        "3ds/src/main_3ds.cpp",
    ]

    cpp_flags = arch_flags + [
        "-std=gnu++20", "-fno-exceptions", "-fno-rtti", "-fno-strict-aliasing", "-DNDEBUG", "-w",
        f"-I{ROOT}/3ds/include",
        f"-I{args.out_dir}",
        f"-I{LIBCTRU_INC}",
        f"-I{ROOT}/include",
        f"-I{ROOT}/src",
        f"-I{ROOT}/src/port",
        f"-I{ROOT}/src/port/ps1_library",
    ]
    shim_c_flags = arch_flags + [
        "-std=gnu11", "-fno-strict-aliasing", "-w",
        "-include", prefix_3ds,
        "-include", game_prefix,
        f"-I{ROOT}/3ds/include",
        f"-I{LIBCTRU_INC}",
        f"-I{ROOT}/include",
        f"-I{ROOT}/src",
        f"-I{ROOT}/src/port",
        f"-I{ROOT}/src/port/ps1_library",
    ]

    # Track newest header mtime across 3ds/ and src/port/ so header ABI changes always recompile dependent C++ units
    hdr_mtime = 0.0
    for hdir in (os.path.join(ROOT, "3ds"), os.path.join(ROOT, "src/port")):
        for dp, _, fns in os.walk(hdir):
            for fn in fns:
                if fn.endswith((".h", ".hpp")):
                    mt = os.path.getmtime(os.path.join(dp, fn))
                    if mt > hdr_mtime:
                        hdr_mtime = mt

    cpp_tasks = []
    link_objs = [shbin_o]
    for rel in shim_s:
        abs_p = os.path.join(ROOT, rel)
        out_o = os.path.join(obj_3ds_dir, rel.replace("/", "__")[:-2] + ".o")
        link_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < os.path.getmtime(abs_p):
            cpp_tasks.append((GCC, ["-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard"], abs_p, out_o, rel))
    for rel in shim_c:
        abs_p = os.path.join(ROOT, rel)
        out_o = os.path.join(obj_3ds_dir, rel.replace("/", "__")[:-2] + ".o")
        link_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < max(os.path.getmtime(abs_p), hdr_mtime):
            cpp_tasks.append((GCC, shim_c_flags, abs_p, out_o, rel))
    for rel in upstream_cpp + shim_cpp:
        abs_p = os.path.join(ROOT, rel)
        out_o = os.path.join(obj_3ds_dir, rel.replace("/", "__")[:-4] + ".o")
        link_objs.append(out_o)
        if args.rebuild or not os.path.exists(out_o) or os.path.getmtime(out_o) < max(os.path.getmtime(abs_p), hdr_mtime):
            cpp_tasks.append((GXX, cpp_flags, abs_p, out_o, rel))

    tls = os.environ.get("ROCKMAN_MBEDTLS", f"{DKP}/portlibs/3ds")
    if not os.path.isfile(f"{tls}/include/mbedtls/ssl.h"):
        ap.error("Install 3ds-mbedtls or set ROCKMAN_MBEDTLS to the installed prefix")
    transport = f"{ROOT}/3ds/src/online/update_http.c"
    obj = os.path.join(obj_3ds_dir, "update_http.o")
    link_objs.append(obj)
    cpp_tasks.append((GCC, arch_flags + ["-std=gnu11", f"-I{LIBCTRU_INC}", f"-I{tls}/include"], transport, obj, "MML2 HTTPS"))
    print(f"[3/3] Compiling {len(cpp_tasks)} 3DS platform/audio/GPU files...", flush=True)
    if cpp_tasks:
        def worker2(t):
            cc, flags, src, out_o, label = t
            run_checked([cc] + flags + ["-c", src, "-o", out_o], label)
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            list(ex.map(worker2, cpp_tasks))

    elf_p  = os.path.join(args.out_dir, "Elysium3DS.elf")
    smdh_p = os.path.join(args.out_dir, "Elysium3DS.smdh")
    out_3dsx = os.path.join(args.out_dir, "RockManDash2.3dsx")

    print("Linking Elysium3DS.elf...", flush=True)
    link_cmd = [
        GXX, "-specs=3dsx.specs", "-g", "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-Wl,--start-group",
    ] + link_objs + [
        lib_plat, lib_game, f"-L{tls}/lib", "-lmbedtls", "-lmbedx509", "-lmbedcrypto",
        "-Wl,--end-group",
        f"-L{LIBCTRU_LIB}", "-lcitro3d", "-lctru", "-lm",
        "-o", elf_p,
    ]
    run_checked(link_cmd, "link/Elysium3DS.elf")
    custom_icon = os.path.join(ROOT, "3ds/assets/icon.png")
    icon_p = custom_icon if os.path.exists(custom_icon) else f"{DKP}/libctru/default_icon.png"
    smdh_args = []
    if os.path.exists(TOOL_SMDH) and os.path.exists(icon_p):
        run_checked([
            TOOL_SMDH, "--create",
            "RockManDash2",
            "Mega Man Legends 2 Native 3DS Port (Elysium)",
            "PhantaAura / BlackhawkGT",
            icon_p, smdh_p,
        ], "smdhtool")
        smdh_args = [f"--smdh={smdh_p}"]
    run_checked([TOOL_3DSX, elf_p, out_3dsx] + smdh_args, "3dsxtool")
    print(f"BUILT: {out_3dsx} ({os.path.getsize(out_3dsx)} B)")

    if args.cia:
        import math, struct, zlib
        rsf_p = os.path.join(ROOT, "3ds/assets/Elysium3DS.rsf")
        custom_cgfx = os.path.join(ROOT, "3ds/assets/banner.cgfx")
        bnr_png = os.path.join(args.out_dir, "elysium_banner.png")
        bnr_wav = os.path.join(args.out_dir, "elysium_banner.wav")
        bnr_bin = os.path.join(args.out_dir, "Elysium3DS.bnr")
        cia_p   = os.path.join(args.out_dir, "RockManDash2.cia")
        if not os.path.exists(custom_cgfx):
            # Original clean geometric 256x128 gradient banner fallback (zero copyrighted assets)
            w, h = 256, 128
            raw = bytearray()
            for y in range(h):
                raw.append(0)
                for x in range(w):
                    t = y / float(h - 1)
                    r = int(14 + 28 * (1.0 - t))
                    g = int(34 + 68 * (1.0 - t))
                    b = int(78 + 110 * (1.0 - t))
                    if (x + y) % 16 == 0 or (x - y) % 16 == 0:
                        r, g, b = min(255, r + 10), min(255, g + 14), min(255, b + 18)
                    if 2 <= y <= 5 or h - 6 <= y <= h - 3:
                        r, g, b = 230, 185, 76
                    raw.extend((r, g, b, 255))
            def chunk(tag, data):
                return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
            ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
            with open(bnr_png, "wb") as f:
                f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
        sr = 22050
        ns = int(sr * 1.6)
        notes = [(0.00, 523.25), (0.11, 659.25), (0.22, 783.99), (0.34, 1046.50)]
        pcm = bytearray()
        for i in range(ns):
            t = i / sr
            acc = 0.0
            for t0, freq in notes:
                if t >= t0:
                    dt = t - t0
                    env = min(1.0, dt / 0.015) * math.exp(-dt * 2.6)
                    acc += env * (0.65 * math.sin(2.0 * math.pi * freq * dt) +
                                  0.25 * math.sin(4.0 * math.pi * freq * dt) +
                                  0.10 * math.sin(6.0 * math.pi * freq * dt))
            pcm.extend(struct.pack("<h", max(-32767, min(32767, int(acc * 7500.0)))))
        with open(bnr_wav, "wb") as wf:
            wf.write(b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " +
                     struct.pack("<IHHIIHH", 16, 1, 1, sr, sr * 2, 2, 16) +
                     b"data" + struct.pack("<I", len(pcm)) + bytes(pcm))
        if os.path.exists(custom_cgfx):
            run_checked(["bannertool", "makebanner", "-ci", custom_cgfx, "-a", bnr_wav, "-o", bnr_bin], "bannertool")
        else:
            run_checked(["bannertool", "makebanner", "-i", bnr_png, "-a", bnr_wav, "-o", bnr_bin], "bannertool")
        run_checked([
            "makerom", "-f", "cia", "-target", "t", "-exefslogo",
            "-o", cia_p, "-elf", elf_p, "-rsf", rsf_p, "-icon", smdh_p, "-banner", bnr_bin,
        ], "makerom")
        print(f"BUILT: {cia_p} ({os.path.getsize(cia_p)} B)")


if __name__ == "__main__":
    main()
