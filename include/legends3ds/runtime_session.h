#pragma once
#include <functional>
#include "legends3ds/source_angle.h"
#include "legends3ds/source_gameplay_camera.h"
#include "legends3ds/bottom_screen.h"
#include "legends3ds/mml_message.h"
#include "legends3ds/player_runtime.h"
#include "legends3ds/player_collision.h"
#include "legends3ds/player_contact_runtime.h"
#include "legends3ds/reference_tables.h"
#include "legends3ds/st00_event.h"
#include "legends3ds/save_state.h"
#include "legends3ds/source_save_block.h"
#include "legends3ds/tutorial_runtime.h"
#include "legends3ds/l3map.h"
#include "legends3ds/actor_detection.h"
#include "legends3ds/source_audio_queue.h"
#include "legends3ds/source_event_pipeline.h"
#include "legends3ds/source_palette_c0.h"
#include "legends3ds/scene_e0.h"
#include "legends3ds/source_main_loop.h"
#include "legends3ds/source_scene_actor40.h"
#include "legends3ds/source_scene_actor40_pose.h"
#include "legends3ds/source_scene_actor40_init.h"
#include "legends3ds/source_scene_actor40_update.h"
#include "legends3ds/source_effects.h"
#include "legends3ds/source_effect_dispatch.h"
#include "legends3ds/source_loop_snapshot.h"
#include "legends3ds/source_event_random_tape.h"
#include "legends3ds/source_event_package.h"
#include "legends3ds/source_event_command_package.h"
#include "legends3ds/source_door_event.h"
#include "legends3ds/source_st00_post_win.h"
#include "legends3ds/source_st02_event4_actors.h"
#include "legends3ds/source_st03_event8.h"
#include "legends3ds/source_door_locks.h"
#include "legends3ds/source_st0c.h"
#include "legends3ds/source_st04.h"
#include "legends3ds/source_st09.h"
#include "legends3ds/source_st03_s6.h"
#include "legends3ds/source_st04_s7.h"
#include "legends3ds/source_st05_s8.h"
#include "legends3ds/source_st05_s8d.h"
#include "legends3ds/source_st03_s9.h"
#include "legends3ds/source_st05_s9.h"
#include "legends3ds/source_st05_s10.h"
#include "legends3ds/source_st05_tanks.h"
#include "legends3ds/source_st05_mech.h"
#include "legends3ds/source_st05_mech_shot.h"
#include "legends3ds/source_st06_s8b.h"
#include "legends3ds/source_stage_load.h"
#include "legends3ds/source_tutorial_triggers.h"
#include "legends3ds/source_gate_e007.h"
#include "legends3ds/source_target_e008.h"
#include "legends3ds/source_box_e005.h"
#include "legends3ds/source_hit_proxy.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_map>
#include <array>
#include <functional>

namespace l3 {
struct SourceSceneViewProfile;

struct RuntimeVec3i { int32_t x=0,y=0,z=0; };
struct SceneE0FirstUpdatePass {
    SceneE0Status status=SceneE0Status::NeedsFields;
    uint8_t initialized_count=0,updated_count=0,held_count=0;
    std::array<SceneE0Result,32> slots{};
    // Exact stores, CANDIDATE chronology: the full original main-phase/busy
    // gate is not owned by RuntimeSession. This service must be opt-in.
    bool diagnostic_chronology=true;
};

// Diagnostic replay initialization, never a save/progression contract. These
// scalar fields are sufficient to start a measured ordinary-locomotion window
// without exposing a writable Player_work object or importing executable data.
struct RuntimePlayerReplaySeed {
    RuntimeVec3i position{};
    std::array<int32_t,3> fixed_position{};
    uint16_t yaw = 0;
    std::array<uint8_t,3> state{{1,0,1}};
    std::array<int16_t,3> velocity_work{};
    uint8_t work_0b = 0, contact_state = 0;
    uint8_t animation_request = 0, animation_pose = 0;
    uint8_t animation_countdown = 1, animation_record_byte2 = 0;
    int8_t animation_signed_control = 0;
    int8_t direction = 0, previous_direction = 0;
    int16_t direction_yaw_offset = 0, turn_accumulator = 0;
};

struct RuntimeInputFrame {
    uint16_t held_psx_mask = 0;
    bool fire_pressed = false;
    bool fire_held = false;   // native Y held: presented to the Buster button mask +0x13A
    bool lock_pressed = false;
    bool lock_held = false;
    bool advance_dialogue = false;
    bool dialogue_left = false, dialogue_right = false;   // choice cursor edges
    bool pause_pressed = false;
    bool skip_held = false;
    // Platform-delivered button edges retained between fixed gameplay updates.
    // This feeds the original +11E field without pretending the key is held.
    uint16_t pressed_psx_mask = 0;
    // A source event may commit an authored player position while its camera
    // is active. The original ST00 event-3 entry does this with a neutral pad;
    // it is not ordinary locomotion and intentionally bypasses map collision.
    // Dialogue, cutscene and the source player's update gate still win.
    std::optional<RuntimeVec3i> source_event_player_position;
};

struct RuntimeTarget {
    uint32_t id = 0;
    RuntimeVec3i position{};
    uint16_t radius = 0x40;
    int32_t hp = 1;
    bool active = true;
    bool targetable = true;
};

struct RuntimeProjectile {
    uint32_t serial = 0;
    RuntimeVec3i position{};
    RuntimeVec3i velocity{};
    uint16_t age = 0;
    uint16_t lifetime = 60;
    uint16_t radius = 0x20;
    int16_t damage = 1;
    bool active = true;
};

struct RuntimeCombatTuning {
    // These values live outside Classic compatibility work on purpose.  They are
    // integration defaults until their owning original routines are translated;
    // parity code can replace them without changing the session API.
    int32_t projectile_speed = 0x80;
    uint16_t projectile_lifetime = 60;
    uint16_t projectile_radius = 0x20;
    int16_t projectile_damage = 1;
    uint16_t max_projectiles = 8;
    int32_t lock_range = 0x00D0; // retail USA lock acceptance threshold (< 0xD0)
};

struct RuntimeCameraPose {
    RuntimeVec3i eye{};
    RuntimeVec3i look_at{};
    uint16_t yaw = 0;
};

enum class RuntimeCameraOwner : uint8_t { Gameplay, Script };

struct RuntimeCameraState {
    RuntimeCameraOwner owner = RuntimeCameraOwner::Gameplay;
    RuntimeCameraPose current{};
    RuntimeCameraPose start{};
    RuntimeCameraPose target{};
    uint16_t transition_frame = 0;
    uint16_t transition_frames = 0;
};

struct RuntimeAudioRequest {
    MessageRef source{};
    std::vector<uint8_t> args;
    uint32_t command_id = 0;
};


struct RuntimeScriptRequest {
    MessageRef source{};
    uint8_t opcode = 0;
    MmlRuntimeEventKind kind = MmlRuntimeEventKind::Control;
    std::vector<uint8_t> args;
};

struct RuntimeDialogueState {
    bool active = false;
    bool waiting_for_advance = false;
    bool waiting_for_script = false;
    bool waiting_for_audio = false;
    uint32_t waiting_audio_id = 0;
    uint16_t wait_frames = 0;
    MessageRef ref{};
    std::vector<uint8_t> visible_glyphs;
    std::vector<RuntimeAudioRequest> audio_requests;
    std::vector<RuntimeScriptRequest> script_requests;
    // Tutorial-trigger messages (E0/06) run the source controls inline and do
    // not take gameplay ownership: the handlers freeze through player +0xBD.
    bool source_controls_inline = false;
    bool gates_gameplay = true;
    std::vector<std::pair<uint16_t,uint16_t>> call_stack; // 0x99 CALL return points
    bool waiting_for_choice = false;                     // 0x97 MULTI
    bool closing = false;                                // 0x84 CLOSE delay (CANDIDATE: u16 frames)
    // Message state bits: 0xA1 sets 0x20000000 (no typing blip), 0xA2 clears
    // it; AUDIO sets 0x40000. Glyphs request 0x84 only with both clear.
    bool no_char_sfx_20000000 = false, voiced_40000 = false;
    uint8_t choice = 0;
    std::vector<uint8_t> choice_targets;                 // per 0x96 option; 0xFF continues
    std::vector<uint16_t> option_glyph_at;               // visible_glyphs index of each option
    uint8_t pending_step_op = 0;                         // 0xB2 / 0xB3 / 0xB4: recharge step still running
    int16_t side_window_block = -1;                      // 0x99 with slot != 0: block opened in that slot
};

struct RuntimeCheckpoint {
    RuntimeSaveState save{};
};
struct RuntimeCutsceneCompletionContract {
    uint32_t id = 0;
    std::vector<uint16_t> flags_on;
    std::vector<uint16_t> flags_off;
    std::optional<size_t> destination_location;
    RuntimeVec3i destination_position{};
    uint16_t destination_yaw = 0;
    bool buster_enabled = true;
    bool stop_dialogue = true;
};


struct RuntimeAuxTrigger {
    size_t record_index = 0;
    St00AuxMatchKind kind = St00AuxMatchKind::None;
    St00ContactSample sample{};
};


struct RuntimeLocationRegistration {
    RuntimeMap map;
    size_t map_area_index = 0;
    TutorialRuntimeArea area;
};

struct RuntimeRetailContactResolution {
    int32_t result = 0;
    L3RetailContactScratch scratch{};
};

struct RuntimeMapProbe {
    bool in_area = false;
    std::optional<RuntimeCellRef> cell;
    const RuntimeMapIdx* idx = nullptr;
    const RuntimeMapDescriptor* descriptor = nullptr;
    std::optional<uint16_t> contact_list_index;
    std::vector<RuntimeContactGroupRef> contact_groups;
};

// Portable integration session.  It deliberately composes proved compatibility
// helpers and cooked disc-derived data but keeps still-unproved combat/camera
// constants in explicit tuning structs.  That lets parity research replace one
// subsystem at a time without creating a second gameplay implementation.
class RuntimeSession {
public:
    const ActorDetectionGlobals& actor_detection_globals() const noexcept {return actor_detection_globals_;}
    void notify_actor_detection() noexcept {notify_actor_detection_8005d4c0(actor_detection_globals_);}
    // Explicit original fresh-game initialization; generic sessions and restored
    // saves do not infer the selector from an authored/native save field.
    void initialize_fresh_source_statistics_8001326c() noexcept {source_stats_selector_=1;}
    // New Game flags of main phases 0 and 1 (initialize_source_game_start_flags_80015634):
    // replaces flags 0x000..0x7FF. The stats selector is the one 0x8001326c stored.
    void initialize_source_game_start_flags_80015634() noexcept;
    // DIAGNOSTIC opening skip (opening_skip.txt / no source event boot): event 1 is not
    // played, so its end flag 0x381 (0x8001D9F0) and 0x604's clear are applied here.
    void apply_skipped_opening_event1_end() {set_story_flag(1540,false);set_story_flag(0x381,true);}
    const std::optional<uint8_t>& source_stats_selector() const noexcept {return source_stats_selector_;}
    SourceAudioQueue& source_audio_queue() noexcept {return source_audio_queue_;}
    const SourceAudioQueue& source_audio_queue() const noexcept {return source_audio_queue_;}
    // Explicit source-owner bindings. Loading a poll package alone does not
    // invent original initial work, flag values, transition or busy globals.
    void bind_source_event_profile(SourceEventPollProfile profile,int8_t source_stage);
    void bind_source_event_state(SourceEventWork work,SourceEventFlagSnapshot flags,
        std::optional<int16_t> player_hp,std::optional<int8_t> transition,
        std::optional<int16_t> busy) noexcept;
    void update_source_event_globals(std::optional<int16_t> player_hp,
        std::optional<int8_t> transition,std::optional<int16_t> busy) noexcept;
    const std::optional<SourceEventWork>& source_event_work() const noexcept {return source_event_work_;}
    const SourceEventStepResult& source_event_result() const noexcept {return source_event_result_;}
    const SourceEventFlagSnapshot& source_event_flags() const noexcept {return source_event_flags_;}
    // Explicit fresh ST00/player/logical-driver prefixes only. This diagnostic
    // entry does not execute the full original NewGame/fade/cutscene sequence.
    bool initialize_fresh_source_event_subset_st00() noexcept;
    void bind_source_event_consumers(SourceEventPlayerKnown player_known,
        SourceEventDriverContext driver,SourceEventDriverIntentQueue intents,
        std::optional<uint8_t> byte_800c1b93={}) noexcept;
    const SourceEventDriverIntentQueue& source_event_driver_intents() const noexcept {return source_event_driver_intents_;}
    const SourceEventPlayerKnown& source_event_player_known() const noexcept {return source_event_player_known_;}
    void bind_source_event_phase2_package(SourceEventPhase2Package package) noexcept;
    const SourceEventCommandQueue& source_event_command_queue() const noexcept {return source_event_commands_;}
    std::optional<SourceEventCommandRequest> source_event_command_request() const noexcept {
        return source_event_command_front_request(source_event_commands_);
    }
    // Metadata admits cold source fields only. Transport receipts must come
    // from a real owning backend; packet acceptance never implies CD success.
    void bind_source_event_command_package(SourceEventCommandPackage package) noexcept;
    bool deliver_source_event_cd_receipts(const SourceEventCommandInputs& inputs) noexcept;
    size_t source_event_cd_receipts_pending() const noexcept {return source_event_cd_inputs_.receipt_count;}
    const SourceEventCommandResult& source_event_command_result() const noexcept {return source_event_command_result_;}
    const SourceEventCommandContext& source_event_command_context() const noexcept {return source_event_command_context_;}
    const SourceEventCdMixQueue& source_event_cd_mix_intents() const noexcept {return source_event_cd_mix_intents_;}
    bool acknowledge_source_event_cd_mix(size_t count) noexcept;
    // Profile binds startup only; pending scheduler intents do not acknowledge
    // original BIOS callback execution or fade presentation/completion.
    bool bind_source_fade_profile(SourceFadeStartupProfile profile) noexcept;
    const SourceFadeContext& source_fade_context() const noexcept { return source_fade_context_; }
    const SourceFadeSchedulerIntentQueue& source_fade_intents() const noexcept { return source_fade_intents_; }
    // Explicit native scheduler pass; never a PS1 BIOS thread receipt or a
    // guessed wall-clock fade duration. Fresh ST00 owns the source budget2
    // initialization; unsupported ownership must invalidate that byte.
    SourceFadeCallbackResult service_source_fade_scheduler() noexcept;
    void bind_source_fade_scheduler_budget(std::optional<uint8_t> value) noexcept {
        source_fade_endpoint_hold_=value;
    }
    void invalidate_source_fade_scheduler_budget() noexcept { source_fade_endpoint_hold_.reset(); }
    const SourceFadeCallbackState& source_fade_callback_state() const noexcept { return source_fade_callback_; }
    // 0x80017C30(type) for the mode-0 types (0..3, 8..11) outside an event.
    SourceFadeStartupResult start_source_fade_80017c30(uint8_t type) noexcept {
        // Boot leaves no fade running (0x80098A70/72 = 0, as the title assumes).
        for(size_t i=8;i<12;++i)if(!source_fade_context_.work_80098a68.known[i]){
            source_fade_context_.work_80098a68.raw[i]=0;source_fade_context_.work_80098a68.known[i]=1;}
        return consume_source_fade_startup_80017c30_mode0(source_fade_context_,
            source_fade_profile_?&*source_fade_profile_:nullptr,&source_fade_intents_,type);
    }
    // 0x80098A72, the fade-busy halfword (0 when idle or unknown).
    int16_t source_fade_busy_80098a72() const noexcept {
        const auto& w=source_fade_context_.work_80098a68;
        if(!w.known[10]||!w.known[11])return 0;
        return int16_t(uint16_t(w.raw[10])|(uint16_t(w.raw[11])<<8));
    }
    // No fade queued or running and 0x80098A72 == 0 (what the waits test).
    bool source_fade_idle() const noexcept {
        return source_fade_busy_80098a72()==0&&!source_fade_callback_.running&&!source_fade_intents_.count;
    }
    SourceFadePresentation source_fade_presentation() const noexcept {
        return describe_source_fade_presentation(source_fade_context_);
    }
    void bind_source_event_phase5_profile(SourceEventPhase5Profile profile) noexcept;
    SourceEventPhase5ResourceStatus bind_source_event_phase5_resources() noexcept;
    const SourceEventPhase5ResourceBinding& source_event_phase5_resources() const noexcept { return source_event_phase5_resources_; }
    const SourceEventPhase5Context& source_event_phase5_context() const noexcept { return source_event_phase5_context_; }
    const SourceEventPhase6Context& source_event_phase6_context() const noexcept { return source_event_phase6_context_; }
    const SourcePropForeignGlobals& source_prop_foreign_globals() const noexcept { return source_prop_foreign_globals_; }
    // A source-produced request is retained until the destination preparation
    // commits. This never supplies missing display/CD/heading ownership.
    std::optional<SourceEventHandoffTransitionIntent> source_area_handoff() const noexcept;
    bool can_commit_source_area_handoff() const noexcept;
    // Prepare the destination before publishing the exact original spawn
    // stores. Failed preparation retains the source intent and player work.
    bool commit_source_area_handoff();
    // Player door event 0x80050C2C case 3, evaluated after player contact
    // while story flag 0x200 is clear. A request is retained until committed.
    const SourceDoorResult& source_door_result() const noexcept { return source_door_result_; }
    std::optional<SourceEventHandoffTransitionIntent> source_door_transition() const noexcept;
    bool can_commit_source_door_transition() const noexcept;
    // Event 0 (0x800485E4) runs in tick() from the request: phase 0, then
    // phase-1 substates 0..5 (turn to the door, open it via 0x7B1, forced
    // walk 0x80048A9C, close it, 356C = 1). The transition is offered only
    // while substate 6 waits for the area load. The commit is the loader:
    // spawn 80015EE8, substates 6..8 (one counted frame each, CANDIDATE: the
    // PS1 load takes longer) and the arrival 80048898. Substates 9..13 (open
    // the destination door, second walk, close) and phase 2 follow in tick().
    bool commit_source_door_transition();
    const SourceDoorEvent0& source_door_event0() const noexcept { return source_door_event0_; }
    // A door's fade-out has ended and its load has not committed yet: the
    // fade plane (black) stays on screen.
    bool source_fade_holds_screen() const noexcept { return source_leave_fade_==2||source_fade_type21_.step!=0; }
    // Fade type 21's band sums for this frame (door loads), or nullptr.
    const std::array<uint16_t,240>* source_fade_bands() const noexcept { return source_fade_bands_; }
    const std::vector<SourceDoorObject>& source_door_objects() const noexcept { return source_door_objects_; }
    // ST00 post-win events 3 (0x80102058) and 2 (0x8010194C), started in
    // tick() when the event poll selects them (flags 0x606 / 0x605) and run
    // natively over the cooked L3CS tables (source_st00_post_win.h). The CD
    // request (0x8001D58C) waits for the platform's acknowledgement
    // (0x8001D878). Event 3's hand-off (stage 0 area 4, (0,0,0)) is offered as
    // a transition; the commit is the loader: spawn 80015EE8 and Area 4's init
    // prefix (flag 0x605), after which event 2 starts. Event 2's hand-off asks
    // for stage 2, which the port does not load: it is retained and reported.
    bool bind_source_post_win_profile(SourcePostWinProfile profile) noexcept;
    // ST03 event 8 (scene 0 only); see source_st03_event8.h.
    bool bind_st03_event8_profile(St03Event8Profile profile) noexcept;
    // The stage init door locks 0x8001E4C4 (stages other than ST03, which runs its own 0x801007B4).
    // Field objects outside ST03 (the ST0C guard): the generic NPC tables and spawn set 0.
    void bind_field_objects_profile(St03Event8Profile profile) noexcept { st03_event8_profile_=std::move(profile); }
    // S6 (source_st03_s6.h): events 0x60 / 0x61 and Roll at the car; the
    // workshop's message bank (SUPPORT.BIN STFF_FD.MSG) is bank `workshop_bank`.
    void bind_st03_s6_profile(St03S6Profile profile) noexcept { st03_s6_profile_=std::move(profile); }
    void bind_workshop_bank(uint16_t bank) noexcept { workshop_bank_=bank; }
    const St03Workshop& st03_workshop() const noexcept { return workshop_; }
    const std::array<std::optional<St03S6Actor>,kSt03ObjectSlots>& st03_s6_actors() const noexcept { return st03_s6_actors_; }
    const std::array<std::optional<St04Kid>,kSt03ObjectSlots>& st04_kids() const noexcept { return st04_kids_; }
    uint8_t st04_area0_state() const noexcept { return st04_area0_state_; }
    void bind_st05_event12_profile(St05Event12Profile p) noexcept { st05_event12_profile_=std::move(p); }
    void bind_st06_event_profile(St06EventProfile p) noexcept { st06_event_profile_=std::move(p); }
    void bind_st05_event5_profile(St05Event5Profile p) noexcept { st05_event5_profile_=std::move(p); }
    void bind_st05_event14_profile(St05Event14Profile p) noexcept { st05_event14_profile_=std::move(p); }
    void bind_st05_event6_profile(St05Event6Profile p) noexcept { st05_event6_profile_=std::move(p); }
    // A story variant of a map area's EBD (ST05 area 0 = ST05_00B.EBD after flag 2): every
    // location on that map area, and the active one, takes it. Returns the locations changed.
    size_t replace_map_area_ebd(size_t map_area,const EbdDirectory& ebd);
    const std::array<std::optional<St05Dog>,kSt03ObjectSlots>& st05_dogs() const noexcept { return st05_dogs_; }
    const std::array<std::optional<St03RollV2>,kSt03ObjectSlots>& st03_roll_v2() const noexcept { return st03_roll_v2_; }
    const std::array<std::optional<St05PoleTron>,kSt03ObjectSlots>& st05_pole_trons() const noexcept { return st05_pole_trons_; }
    bool st05_event_busy() const noexcept { return st05_event_busy_; }
    const std::array<St05Controller,4>& st05_controllers() const noexcept { return st05_controllers_; }
    const std::array<std::optional<St05Actor>,kSt03ObjectSlots>& st05_actors() const noexcept { return st05_actors_; }
    void bind_stage_door_locks(StageDoorLocks locks) noexcept { stage_door_locks_=std::move(locks); stage_door_locks_applied_=false; }
    const St03Event8& st03_event8() const noexcept { return st03_event8_; }
    // 0x8001E550 over a running stage event's camera block (0x800BC738): the
    // target is block +8 plus +0x98, or for a tracked block (0x8001E5BC) the
    // event slot's 16.16 position plus +0xA8. Nothing before the program has
    // set a distance, after the event ends (0x800A395C = 1) or for an
    // unsupported program (the gameplay camera stays).
    std::optional<SourceCameraView> stage_event_camera_view() const noexcept {
        const auto& ev=st03_event8_;
        if(!ev.active||!ev.camera_program||ev.camera.unsupported)return stage_static_camera_;
        auto v=source_camera_view(ev.camera);
        if(ev.camera.tracked){
            const size_t slot=ev.camera.tracked_slot;
            if(slot>=st03_objects_.size()||!st03_objects_[slot].w.live)return std::nullopt;
            for(size_t i=0;i<3;++i)
                v.target[i]=int32_t(uint32_t(st03_objects_[slot].w.fixed_1c[i])+uint32_t(ev.camera.word_a8[i]))>>16;
        }
        if(v.distance<=0||v.shift>2)return std::nullopt;
        return v;
    }
    const St03Event8Step& st03_event8_step() const noexcept { return st03_event8_step_; }
    std::optional<uint8_t> st03_area1_object_set() const noexcept { return st03_area1_object_set_; }
    bool source_post_win_profile_bound(uint8_t event) const noexcept {
        const size_t i=event==3?0:event==2?1:event==4?2:3;return i<3&&source_post_win_profiles_[i].has_value();
    }
    const SourcePostWinEvent& source_post_win_event() const noexcept { return source_post_win_; }
    const SourcePostWinStep& source_post_win_step() const noexcept { return source_post_win_step_; }
    // ST02 event 4's family-0x20 actors (slots 3 and 4) and their last update.
    const std::array<St02EventActorWork,5>& source_st02_event4_actors() const noexcept { return source_st02_actors_; }
    const std::array<St02EventActorTick,5>& source_st02_event4_actor_ticks() const noexcept { return source_st02_actor_ticks_; }
    const St02ActorBankSequence& source_st02_event4_sequence() const noexcept { return source_st02_sequence_; }
    // The event-4 actors to draw this frame (live, drawn bit set, model and
    // pose resolved), with their part matrices in raw terrain units.
    struct St02ActorDraw { uint8_t slot=0; const ActorMeshResource* mesh=nullptr; ImportedActorPoseMatrices matrices{}; };
    size_t source_st02_event4_draws(std::array<St02ActorDraw,5>& out) const noexcept;
    // ST03 scene objects (generic NPCs) drawn like ST02's scene actors.
    // Tanks keep their gameplay slots. Extra draws reuse the owner's visibility bit.
    using SceneDraws = std::array<St02ActorDraw,kSt03ObjectSlots+3*2+1>;
    size_t source_st03_object_draws(SceneDraws& out) const noexcept;
    const std::array<St03Npc,kSt03ObjectSlots>& st03_objects() const noexcept { return st03_objects_; }
    const std::array<St03NpcTick,kSt03ObjectSlots>& st03_object_ticks() const noexcept { return st03_object_ticks_; }
    const std::array<std::optional<St09TrappedMan>,kSt03ObjectSlots>& st09_trapped() const noexcept { return st09_trapped_; }
    const std::array<St09TrappedManTick,kSt03ObjectSlots>& st09_trapped_ticks() const noexcept { return st09_trapped_ticks_; }
    // The class-20 pool as the trapped man scans it (0x801080B8): the actor
    // runtime's live class-20 objects other than class 0x13, set each frame.
    void set_field_enemies(std::vector<std::array<int16_t,2>> points) { field_enemies_ = std::move(points); }
    const std::optional<SourcePostWinHandoff>& source_post_win_handoff() const noexcept { return source_post_win_handoff_; }
    std::optional<uint32_t> pending_source_post_win_cd() const noexcept {
        return source_post_win_cd_done_?std::nullopt:source_post_win_cd_;
    }
    void acknowledge_source_post_win_cd(uint32_t request) noexcept {
        if(source_post_win_cd_&&*source_post_win_cd_==request)source_post_win_cd_done_=true;
    }
    std::optional<SourceEventHandoffTransitionIntent> source_post_win_transition() const noexcept;
    bool can_commit_source_post_win_transition() const noexcept;
    bool commit_source_post_win_transition();
    // Expose a renderer work request only after the original phase-7 caller
    // reaches its missing head-UV reset owner. A frame counter is not a lease.
    // Stage loading (source_stage_load.h). stage() is 0x800C1B60 for this
    // session's cooked data. A post-win hand-off naming another stage is not
    // an area transition: it is offered here, and the 3DS loop rebuilds the
    // session from that stage's data (the request stays until then).
    uint8_t stage() const noexcept { return stage_; }
    void set_stage(uint8_t stage) noexcept { stage_ = stage; }
    std::optional<SourceStageRequest> source_stage_request() const noexcept;
    SourceStageCarry make_stage_carry() const;
    // Into a freshly built session for the new stage: story flags, life,
    // frame count and statistics selector, then the 0x80015EE8 arrival.
    bool apply_stage_load(const SourceStageCarry& carry, const SourceStageArrival& arrival);
    std::optional<uint64_t> source_handoff_display_generation() const noexcept;
    bool bind_source_handoff_display_receipt(const SourceEventHandoffDisplayReceipt&) noexcept;

    bool bind_source_event_phase6_profile(SourceEventPhase6Profile profile) noexcept;
    // Family-C0 palette objects: 0x80017478 sweep over the scene C0 pool.
    void bind_scene_e0_uv_frames(const std::array<std::array<uint8_t,2>,6>* frames) noexcept { scene_e0_uv_frames_=frames; }
    SourcePaletteC0Pass service_source_palette_c0(SourcePaletteBuffer& buffer,const SourcePaletteC0Profile& profile) noexcept {
        return update_source_palette_c0_80017478(source_event_phase5_context_.pool_c0,buffer,profile);}
    // 0x8001E5BC tracked-camera store, run just before the view (0x8001E550).
    bool apply_source_scene_tracked_camera_target() noexcept {
        return source_event_work_&&apply_source_scene_tracked_target_8001e5bc(*source_event_work_,source_event_phase5_context_,source_event_phase6_context_);}
    std::optional<SourceEventSceneOverlayPresentation> source_event_scene_overlay() const noexcept;
    bool acknowledge_source_event_scene_overlay(SourceEventSceneOverlayLease lease) noexcept;
    SceneE0FirstUpdatePass service_diagnostic_scene_e0_first_updates(const SceneE0Resources& resources) noexcept;
    // Diagnostic original callee sweep; main-loop scheduling remains CANDIDATE.
    SceneE0FirstUpdatePass service_diagnostic_scene_e0_updates(const SceneE0Resources& resources,SourceRngService* candidate_rng=nullptr) noexcept;
    bool bind_source_prop_lift_profile(SourcePropLiftProfile profile) noexcept;
    bool initialize_source_scene_projection_from_executable_boot(const SourceSceneViewProfile& profile) noexcept;
    // Explicit source snapshot admission only. The native frontend must not
    // supply its frame counter or normalized controller buttons as this owner.
    void bind_source_main_loop_half_snapshot_1f800002(uint16_t raw) noexcept;
    bool bind_source_loop_snapshot_replay(const SourceLoopSnapshot&) noexcept;
    const SourceLoopSnapshot* source_loop_snapshot_replay() const noexcept {return source_loop_snapshot_?&*source_loop_snapshot_:nullptr;}
    bool source_loop_snapshot_admitted() const noexcept {return source_loop_snapshot_admitted_;}
    SourceLoopSnapshotStatus source_loop_snapshot_status() const noexcept {return source_loop_snapshot_status_;}
    bool bind_source_scene_rng_replay(const SourceEventRandomTapeProfile&) noexcept;
    bool source_recorded_scene_admitted() const noexcept {return source_loop_snapshot_admitted_||source_scene_rng_constructor_admitted_;}
    const SourceEventRandomTapeService& source_scene_rng_replay() const noexcept {return source_scene_rng_tape_;}
    SourceEventRandomTapeStatus source_scene_rng_replay_status() const noexcept {return source_scene_rng_tape_status_;}
    SourceMainLoopPhaseResult source_main_loop_recorded_phase_gate() const noexcept;
    bool service_source_main_loop_tail_80011ecc() noexcept;
    SourceSceneActor40PrefixResult service_diagnostic_scene_actor40_prefix(const SourceSceneActor40Resources&) noexcept;
    SourceSceneActor40PoseCommit service_diagnostic_scene_actor40_initial_pose(const SourceSceneActor40Resources&) noexcept;
    SourceSceneActor40InitializerResult service_diagnostic_scene_actor40_initializer(const SourceSceneActor40Resources&) noexcept;
    SourceSceneActor40SequenceTick service_diagnostic_scene_actor40_sequence(const SourceSceneActor40Resources&) noexcept;
    SourceSceneActor40LaterResult service_diagnostic_scene_actor40_update(const SourceSceneActor40Resources&) noexcept;
    SourceEffectPhase5Batch service_diagnostic_scene_effects() noexcept;
    bool bind_source_effect_dispatch_profile(SourceEffectDispatchProfile) noexcept;
    SourceEffectDispatchBatch service_diagnostic_scene_lower_effects(
        const SourceEffectDispatchInputProvider& = {}) noexcept;
    SourceEffectPhase5Batch service_diagnostic_scene_effect_releases() noexcept;
    const SourceSceneActor40InitializerGlobals& source_scene_actor40_initializer_globals() const noexcept {return source_scene_actor40_initializer_globals_;}
    void initialize_source_main_loop_pads_from_executable_boot_800177cc() noexcept;
    // Platform digital-packet translation; original decoder/repeat is separate.
    // Latches delivered edges for one simulation tick, never seeds scratch2.
    SourceMainLoopPadResult service_source_main_loop_digital_pad_adapter(uint16_t held,uint16_t pressed) noexcept;
    const SourceMainLoopPads& source_main_loop_pads() const noexcept {return source_main_loop_pads_;}
    const SourceMainLoopPadResult& source_main_loop_pad_result() const noexcept {return source_main_loop_pad_result_;}


    RuntimeSession(RuntimeMap map,
                   TutorialRuntimeArea area,
                   std::vector<MmlMessageFile> message_banks,
                   L3QolSettings settings);
    RuntimeSession(const RuntimeSession&) = default;
    RuntimeSession(RuntimeSession&&) = default;
    RuntimeSession& operator=(RuntimeSession&&) = default;
    // Prepare the full copy before replacing any cursor/bank or scene owner.
    RuntimeSession& operator=(const RuntimeSession& other);

    void reset_player(RuntimeVec3i position, uint16_t yaw, uint16_t hp, uint16_t hp_max);
    // OPTION Turn byte 0x800C1B64: the player init passes it to the control
    // profile copy 0x800425FC (0x8003BF2C). 0 = L1/R1 turn, 1 = directional turn.
    void set_turn_setting_800c1b64(uint8_t value);
    uint8_t turn_setting_800c1b64() const { return turn_setting_800c1b64_; }
    // OPTION Free Look byte 0x800C1B65 (0 Reverse, 1 Normal): which of the
    // up/down masks raises the R2 look pitch (0x80041EF4).
    void set_free_look_800c1b65(uint8_t value) { free_look_800c1b65_ = uint8_t(value ? 1 : 0); }
    uint8_t free_look_800c1b65() const { return free_look_800c1b65_; }
    // Candidate diagnostic grid-boundary recovery, not retail physics. Updates
    // position mirrors and the collision snapshot without reloading the area or
    // resetting action, velocity, animation, encounter or queued scene state.
    // Rejects positions outside signed16 storage or the active map area.
    bool recover_player_position_diagnostic(RuntimeVec3i position);
    // Rejects inconsistent mirrors and action states outside the translated
    // ordinary 0/1/2/4 subset. Contact and wider gameplay parity stay unproved.
    bool seed_player_replay_diagnostic(const RuntimePlayerReplaySeed& seed);
    void set_area(size_t area_index, TutorialRuntimeArea area);
    void register_area(size_t area_index, TutorialRuntimeArea area);
    bool transition_to_area(size_t area_index, RuntimeVec3i position, uint16_t yaw);
    bool has_registered_area(size_t area_index) const;
    // Non-owning area lookup for native resource preparation. Invalidated by
    // registry mutation; it does not switch collision, events or player state.
    const TutorialRuntimeArea* registered_area(size_t area_index) const;
    // Global location ids decouple save/progression identity from a map's local area index.
    // This is the path used by multi-stage packs; the tutorial wrappers above remain compatible.
    void register_location(size_t location_id, RuntimeMap map, size_t map_area_index, TutorialRuntimeArea area);
    bool transition_to_location(size_t location_id, RuntimeVec3i position, uint16_t yaw);
    // 0x8002E88C + 0x8002ED6C at area load: reset the C0 pool and spawn the
    // current ST00 area's family-C0 records (palette objects). Run by every
    // area transition; boot bindings and save restores that clear the
    // phase-5 context call it again. Returns the records spawned (0 off ST00).
    size_t respawn_area_c0_objects() noexcept;
    bool has_registered_location(size_t location_id) const;
    // Removing an inactive location releases its registry ownership of the map
    // and area. The active location cannot be removed; saves for removed ids
    // require re-registration before they can be restored.
    bool unregister_location(size_t location_id);
    // Returns the number of location registrations removed. Shared active-map
    // storage stays alive while any session or other registration still owns it.
    size_t release_inactive_locations();
    size_t map_area_index() const { return map_area_index_; }
    // Read-only map inspection; references must not outlive a location change or this session.
    const RuntimeMap& active_map() const { return *map_; }
    const TutorialRuntimeArea& active_area() const { return area_; }
    // Non-owning observation for memory-lifecycle diagnostics. Merely retaining
    // this observer does not prevent an unloaded map from being freed.
    std::weak_ptr<const RuntimeMap> active_map_lifetime() const { return map_; }
    // Bumped whenever an IDX descriptor of the active map changes without a
    // location change (door object 0x8003AC24 swaps) and when leaving an area
    // drops such swaps. Renderers re-read active_map() when it moves.
    uint32_t idx_descriptor_generation() const noexcept { return idx_descriptor_generation_; }
    void set_objective(std::optional<MessageRef> objective);
    void set_reference_tables(ReferenceTables tables);
    bool has_reference_tables() const { return reference_tables_.has_value(); }

    // Feeds the exact ST00 aux matcher with a collision/contact sample.  Matching
    // is data-driven; unproved event side effects stay queued for the script layer.
    void submit_contact_sample(const St00ContactSample& sample,
                               const St00Type3ObjectBounds* type3_bounds = nullptr);
    std::vector<RuntimeAuxTrigger> take_aux_triggers();
    RuntimeMapProbe probe_player_map() const;
    // Applies the exact post-solver position/rollback mutation from USA 0x8004B414.
    // Geometry discovery remains separate, so callers cannot accidentally turn a
    // guessed surface interpretation into retail behavior.
    int32_t apply_retail_contact_resolution(const RuntimeRetailContactResolution& resolution);
    const RuntimePlayerContact& player_contact() const { return player_contact_; }
    // Actual S-record state, not an invented launch delay. The source writes
    // record bytes directly to +A4..A7 (0x8003219C/0x800323B0). Returns false
    // for stale requests, so a previous animation cannot launch a new jump.
    bool submit_player_animation_record(uint8_t request, uint8_t pose_frame,
                                        uint8_t countdown, uint8_t record_byte2,
                                        int8_t signed_control);

    void register_target(RuntimeTarget target);
    void clear_targets();
    const std::vector<RuntimeTarget>& targets() const { return targets_; }
    const std::vector<RuntimeProjectile>& projectiles() const { return projectiles_; }
    std::optional<uint32_t> locked_target_id() const;

    void start_dialogue(MessageRef ref);
    // E0/06 message: inline source controls, no gameplay ownership.
    void start_source_tutorial_dialogue(MessageRef ref);
    // 0.0.15.15 E0/06 tutorial triggers. The catalog is owner-local L3TR data.
    void bind_tutorial_triggers(std::shared_ptr<const TutorialTriggerCatalog> catalog);
    bool tutorial_triggers_active() const { return tutorial_triggers_active_; }
    // ST00 E0/07 floor switches and gates of the active area (0x80115A4C).
    const std::vector<SourceE007Object>& e007_objects() const { return e007_objects_; }
    // ST00 E0/08 targets and doors (0x80115E70) and their shared hit records
    // (0x80122620 + 16 * (parameter & 1)), which the caller registers in the
    // hit-proxy bank each frame from e008_proxy_requests().
    const std::vector<SourceE008Object>& e008_objects() const { return e008_objects_; }
    std::array<SourceHitProxyTarget,2>& e008_hit_targets() { return e008_hit_targets_; }
    // S10 tanks: 0x800341BC (radius 200, a3 0x8000, 0x04880000 / 0x00800000) on their seat point each frame.
    struct TankProxyRequest { std::array<int16_t,3> point{}; size_t slot = 0; };
    const std::vector<TankProxyRequest>& st05_tank_proxy_requests() const { return st05_tank_proxy_requests_; }
    std::array<SourceHitProxyTarget,kSt03ObjectSlots>& st05_tank_hit_targets() { return st05_tank_hit_targets_; }
    void bind_st05_tank_data(St05TankData d) noexcept { st05_tank_data_=std::move(d); }
    // S11: Tron's mech (source_st05_mech.h): 9 hit proxies (0x8011D830) per tick, their targets
    // (+0x450 + 16 k), and the object slot it occupies (drawn by source_st03_object_draws).
    struct MechProxyRequest { std::array<int16_t,3> point{}; uint8_t part = 0; };
    const std::vector<MechProxyRequest>& st05_mech_proxy_requests() const { return st05_mech_proxy_requests_; }
    std::array<SourceHitProxyTarget,9>& st05_mech_hit_targets() { return st05_mech_hit_targets_; }
    const std::optional<St05Mech>& st05_mech() const noexcept { return st05_mech_; }
    size_t st05_mech_shot_count() const noexcept { return st05_mech_shots_.size(); }
    // Diagnostic: each released shot's type, closest approach to the player point, life and whether it hit.
    struct St05MechShotEnd { uint8_t type = 0; int32_t min_dist = 0; uint16_t ticks = 0; bool hit = false; std::array<int16_t,3> end{}; };
    std::vector<St05MechShotEnd> take_st05_mech_shot_ends() { auto v=std::move(st05_mech_shot_ends_); st05_mech_shot_ends_.clear(); return v; }
    template<class F> void for_each_st05_mech_shot(F&& f) const { for(const auto& r:st05_mech_shots_)if(r.s.live)f(r.s); }
    std::optional<size_t> st05_mech_slot() const noexcept { return st05_mech_slot_; }
    bool st05_mech_has_model() const noexcept { return st05_mech_slot_&&st03_object_models_[*st05_mech_slot_].mesh&&st03_object_models_[*st05_mech_slot_].bank; }
    // Area 1 loads ST05_01C (EBD 01c: the mech, family 0x40 class 0, and Tron, class 9) once event 6
    // has ended (0x386) and the fight is not won (0x660). CANDIDATE rule; the loader's variant table is
    // in the EXE and not read.
    bool st05_area1_variant_c() const noexcept { return stage_==5&&story_flag(0x386)&&!story_flag(0x660); }
    const std::array<std::optional<St05Tank>,kSt03ObjectSlots>& st05_tanks() const noexcept { return st05_tanks_; }
    bool st05_key_live() const noexcept { return st05_key_&&st05_key_->live; }
    // Boot-log diagnostic for the S10 crews: live riders and decoded models.
    struct St05CrewDiag { uint8_t riders=0, rider_meshes=0, rider_banks=0, rider_poses=0; bool hop=false, key=false, key_drawn=false; size_t bytes=0; };
    St05CrewDiag st05_crew_diag() const noexcept {
        St05CrewDiag d;
        for (const auto& rr:st05_riders_) if (rr && !rr->r.gone) {
            ++d.riders; const auto& m=st05_rider_models_[rr->r.index_03];
            d.rider_meshes+=m.mesh?1:0;
            d.rider_banks+=m.bank?1:0;
            d.rider_poses+=rr->rider.pose(m)?1:0;
        }
        for (const auto& m:st05_rider_models_) d.bytes+=m.decoded_bytes;
        d.hop=bool(st05_hop_model_.mesh); d.key=bool(st05_key_model_.mesh);
        d.key_drawn=st05_key_ && st05_key_->k.drawn;
        return d;
    }
    // Autoplay / trace only: the tank slot whose rider holds the key (rider +0x0F bit 0x40; riders share their tank's slot).
    std::optional<size_t> st05_key_holder_slot() const noexcept {
        for(size_t q=0;q<st05_riders_.size();++q)if(st05_riders_[q]&&!st05_riders_[q]->r.gone&&(st05_riders_[q]->r.byte_0f&0x40u))return q;
        return std::nullopt;}
    // The key once it is out of the riders' hands (+9 = 3 dropped, 2 thrown, 0 on the ground, 4 taken).
    std::optional<std::array<int16_t,3>> st05_key_free_position() const noexcept {
        if(!st05_key_||!st05_key_->live||st05_key_->k.behaviour_09==1||st05_key_->k.behaviour_09==5)return std::nullopt;
        return st05_key_->pos;}
    uint8_t st05_key_behaviour() const noexcept { return st05_key_&&st05_key_->live?st05_key_->k.behaviour_09:0xFFu; }
    size_t st05_bullet_count() const noexcept { return st05_bullets_.size(); }
    struct E008ProxyRequest { std::array<int16_t,3> point{}; uint8_t record = 0; uint8_t slot = 0; };
    const std::vector<E008ProxyRequest>& e008_proxy_requests() const { return e008_proxy_requests_; }
    // Player +0x184 (0x800B5334): the object 0x800411DC picked, as an index
    // into e008_objects(); +0x182 its distance.
    std::optional<size_t> player_check_target() const { return player_check_target_; }
    std::optional<size_t> player_check_npc() const { return player_check_npc_; }
    bool st03_talk_active() const noexcept { return st03_talk_active_; }
    // Data's Save (message op 0xAC writing main phase 6, docs/research_01516/DATA_MENU.md): the
    // writer stores the 3DS save file; the port has no memory-card screen (CANDIDATE).
    void set_save_writer(std::function<bool(const RuntimeSaveState&)> writer) { save_writer_ = std::move(writer); }
    bool save_screen_active() const noexcept { return save_screen_frames_ != 0; }
    // The host draws the phase-6 screen: op 0xAC(8, 6) then opens it until finish_save_screen()
    // (0x800164B4: sub 1 -> main phase 3, sub 2).
    void set_save_screen_host(bool on) noexcept { save_screen_host_ = on; }
    bool save_screen_open() const noexcept { return save_screen_open_; }
    void finish_save_screen() noexcept { save_screen_open_ = false; save_screen_frames_ = 1; }
    RuntimeSaveState native_save_state() const;
    // Behaviours 6 / 8 (the shop counters): their talk runs on the host's message windows, as the
    // original's talk runner does, instead of the dialogue box. take_window_talk() hands over the
    // block once; the talk counts as active until finish_window_talk().
    std::optional<MessageRef> take_window_talk() noexcept { auto r = window_talk_request_; window_talk_request_.reset(); return r; }
    void finish_window_talk() noexcept { window_talk_open_ = false; }
    std::vector<uint8_t> raw_message_bank(size_t bank) const;
    // Shop results (0xBD): money 0x800C1B2C and, for item 0x23, max life +16 with life at max.
    void set_money_800c1b2c(int32_t money) noexcept { source_money_800c1b2c_ = money; }
    // CONTINUE: 0x8003BE6C's from-save stores (parts, weapons, +0x44C.., regions) onto the player work.
    void restore_player_from_save_block(const uint8_t* block) { restore_source_save_player_8003be6c(block, player_); }
    void raise_life_max(uint16_t add) noexcept;   // the .l3sv state (checkpoint id = marker | stage << 8 | area)
    int save_result() const noexcept { return save_result_; }   // 0 none, 1 written, -1 failed
    // The 0x80065064 inputs from the port's state: play time (+0x0C, the session frame counter,
    // CANDIDATE), money (+0x1C), stage/area (+0x50/+0x51), Turn (+0x54), player work with life /
    // max life at +0x6E / +0xB0, flags.
    // Fields the port does not model stay 0 (UNKNOWN); seeds come from a local LCG (CANDIDATE).
    SourceSaveBlockInputs source_save_block_inputs(uint8_t slot) const;
    // ST00 E0/05 boxes from the conditional list (0x80113EE0); each owns its
    // +0x30 hit record. Proxy and reward requests are consumed by the caller.
    struct E005Box {
        SourceE005Object object; size_t conditional_index = 0; uint8_t slot = 0;
        SourceHitProxyTarget target{};
        uint8_t rng_status = 0xFF;   // last E0 stage status (diagnostic)
        bool reward_without_random = false;
    };
    const std::vector<E005Box>& e005_boxes() const { return e005_boxes_; }
    std::vector<E005Box>& e005_boxes_mutable() { return e005_boxes_; }
    struct E005ProxyRequest { std::array<int16_t,3> point{}; uint32_t mode = 0, word = 0; size_t box = 0; };
    const std::vector<E005ProxyRequest>& e005_proxy_requests() const { return e005_proxy_requests_; }
    struct E005RewardRequest { std::array<int16_t,4> point{}; uint8_t record = 0; };
    std::vector<E005RewardRequest> take_e005_reward_requests() { auto out=std::move(e005_rewards_); e005_rewards_.clear(); return out; }
    // 0x80031618 calls of the E0 objects (E0/05 break 0x801141EC, E0/08
    // debris 0x801165A4 and burst 0x8011669C): the header bytes and the
    // halfwords the caller stores at lane_offset. The effect pool owner
    // allocates them in order; a full pool drops the request like the original.
    struct E0EffectRequest {
        uint8_t work00=0,subtype02=0,parameter03=0,lane_offset=0,lane_count=0;
        std::array<int16_t,4> lanes{};
        uint32_t source=0;   // caller address
    };
    std::vector<E0EffectRequest> take_e0_effect_requests() { auto out=std::move(e0_effects_); e0_effects_.clear(); return out; }
    uint16_t player_check_distance() const { return player_check_distance_; }
    const SourceTutorialTriggers& tutorial_triggers() const { return tutorial_triggers_; }
    const TutorialTriggerTick& tutorial_trigger_tick() const { return tutorial_trigger_tick_; }
    // Live class-0x20 +14/+18 owned by the native actor loop (type 6 reads them).
    void set_tutorial_class20_positions(std::vector<std::array<int16_t,2>> xz) { tutorial_class20_xz_=std::move(xz); }
    // 0x8002EE90 mode last broadcast to mask 0x27E/0x256 (1 pause, 2 resume).
    uint32_t tutorial_pause_mode() const { return tutorial_pause_mode_; }
    std::vector<uint32_t> take_tutorial_voice_requests(){auto out=std::move(tutorial_voice_requests_);tutorial_voice_requests_.clear();return out;}
    void stop_dialogue();
    const RuntimeDialogueState& dialogue() const { return dialogue_; }
    std::vector<RuntimeAudioRequest> take_audio_requests();
    std::vector<RuntimeScriptRequest> take_script_requests();
    void complete_audio(uint32_t command_id);
    void resume_dialogue_script_wait();

    void register_cutscene_completion(RuntimeCutsceneCompletionContract contract);
    void begin_cutscene(uint32_t contract_id);
    void end_cutscene();
    bool cutscene_active() const { return active_cutscene_id_.has_value(); }
    bool cutscene_skippable() const;

    void start_script_camera(const RuntimeCameraPose& target, uint16_t frames);
    void release_script_camera(uint16_t blend_frames);
    const RuntimeCameraState& camera() const { return camera_; }
    // Original gameplay follow camera (0x80038648/0x80038894). Initialized on
    // the first tick after a player reset or area change; updated each tick
    // while the gameplay camera owns the view.
    const SourceGameplayCamera& source_gameplay_camera() const { return source_gameplay_camera_; }

    void tick(const RuntimeInputFrame& input,SourceRngService* candidate_rng=nullptr);
    // Source E0/00 gate/state2 subset. Records retain their retail fields;
    // callbacks, actor AI and group-destruction side effects are not implied.
    const StageObjectList& conditional_spawn_objects() const { return conditional_spawn_objects_; }
    uint32_t conditional_spawn_revision() const { return conditional_spawn_revision_; }
    int8_t conditional_spawn_qualifier() const { return conditional_spawn_qualifier_; }
    // 0x80111AD4/0x80111C2C: when a spawned object's pool slot clears, E0/00
    // sets that record's +20 flag, so a defeated object never respawns.
    // conditional_index is the object's index in conditional_spawn_objects().
    void note_conditional_object_released(size_t conditional_index);
    bool conditional_spawn_controller_active() const { return conditional_spawn_active_; }

    RuntimeVec3i player_position() const;
    uint16_t player_yaw() const;
    uint16_t hp() const { return hp_; }
    // Money 0x800C1B2C (0x80043294 owner). Fresh-session value 0 is CANDIDATE.
    int32_t source_money_800c1b2c() const { return source_money_800c1b2c_; }
    // Commit a reward collection: money and HP (player +0x6E) after
    // 0x80043294 / 0x80043340 ran on copies. HP stays within [0, hp_max].
    void apply_source_reward_collection(int32_t money,int16_t hp) noexcept {
        source_money_800c1b2c_=money;hp_=uint16_t(hp<0?0:(hp>int16_t(hp_max_)?hp_max_:hp));
    }
    uint16_t hp_max() const { return hp_max_; }
    uint32_t frame_counter() const { return frame_counter_; }
    size_t area_index() const { return area_index_; }
    const L3PlayerCompatWork& compat_player() const { return player_; }
    // The Buster fire chain (source_player_fire) owns +0x100..+0x106 and
    // +0x174..+0x178 between session ticks, as the original player callback does.
    L3PlayerCompatWork& source_fire_player_work() { return player_; }
    // Exact byte owner used by the translated normal-Buster callback at
    // original player work +0x198. This does not assign broader semantics to
    // adjacent unknown work fields.
    std::uint32_t source_buster_busy_198() const noexcept {
        return std::uint32_t(player_.bytes[0x198])|
            (std::uint32_t(player_.bytes[0x199])<<8)|
            (std::uint32_t(player_.bytes[0x19a])<<16)|
            (std::uint32_t(player_.bytes[0x19b])<<24);
    }
    void set_source_buster_busy_198(std::uint32_t value) noexcept {
        for(std::size_t i=0;i<4;++i)player_.bytes[0x198+i]=std::uint8_t(value>>(i*8));
    }

    BottomScreenModel bottom_screen_model() const;
    BottomScreenLayout bottom_screen_layout() const;

    void set_story_flag(uint16_t bit, bool value);
    // Player hit box 0x8003C36C (radius 0x20 at +0x3E8, target +0x188, word
    // 0x02000000): registered while +0x110 == 0 and 0x800B55F9 is clear.
    // CANDIDATE: the original also requires work+0 & work+6 & 1, which the
    // port does not maintain for the player.
    // Diagnostic: the three inputs of player_hit_proxy_admitted (+8, +0x110, 0x800B55F9).
    uint32_t player_hit_gate_bits() const noexcept { return (uint32_t(player_.bytes[8])<<16)|(uint32_t(player_.bytes[0x110])<<8)|uint32_t(player_lock_800b55f9_); }
    // DIAGNOSTIC / CANDIDATE (autoplay routes only): the armor byte 0x8004174C reads; not ported otherwise.
    void set_diagnostic_armor_16c(int8_t armor) noexcept { player_.bytes[0x16C]=uint8_t(armor); }
    bool player_hit_proxy_admitted() const noexcept {
        return player_.bytes[0x110]==0 && !player_lock_800b55f9_ && player_.bytes[8]==1;
    }
    // The bank's write into the player's +0x188 target, read by the next update.
    void deliver_player_hit_target(uint32_t packet,uint32_t flags,const std::array<int16_t,3>& point,uint16_t word0e) noexcept;
    // 0x80042208 at the Area 3 boss's defeat (0x800B55F9 = 1).
    void set_player_lock_800b55f9() noexcept { player_lock_800b55f9_ = true; }
    bool player_dead() const noexcept { return player_.bytes[8]==2; }
    // 0x80041AB0 (player state 2) sets main phase 9 / sub 0 on its first
    // frame; the 3DS loop runs source_game_over.h from that request.
    bool consume_game_over_request() noexcept { const bool r=game_over_request_; game_over_request_=false; return r; }
    // 0x8005D9EC: HP from +0xB0 and the depleted flag cleared.
    void refill_player_life_8005d9ec() noexcept;
    void set_actor_angle_steps(const SourceAngleSteps* steps) noexcept { actor_angle_steps_ = steps; }
    // 0x800398F8 tail: store a computed camera shake byte to 0x800A395F.
    void set_camera_shake_800a395f(uint8_t value) { source_gameplay_camera_.shake_800a395f = value; }
    bool story_flag(uint16_t bit) const;
    RuntimeSaveState make_save_state(uint32_t checkpoint_id) const;
    void apply_save_state(const RuntimeSaveState& state);
    RuntimeCheckpoint make_checkpoint(uint32_t checkpoint_id) const;
    void restore_checkpoint(const RuntimeCheckpoint& checkpoint);

    // 0.0.15.0: when the source-backed combat owner (ChildRuntime Buster pool,
    // imported-actor hit/defeat) drives gameplay, the historical candidate
    // projectile and candidate lock-on must not run in parallel. Disabling it
    // drops queued candidate projectiles and any candidate lock. Host sessions
    // keep the candidate path enabled by default for existing regressions.
    void set_candidate_combat_enabled(bool enabled) noexcept {
        candidate_combat_enabled_=enabled;
        if(!enabled){projectiles_.clear();locked_target_index_.reset();}
    }
    bool candidate_combat_enabled() const noexcept { return candidate_combat_enabled_; }
    // Source player fields consulted before any Buster producer is admitted.
    bool player_shot_enabled() const noexcept { return l3_pl00_shot_is_enabled(&player_)!=0; }
    bool player_busy_8004324c() const noexcept { return l3_pl00_state_busy_8004324c(&player_)!=0; }

    RuntimeCombatTuning& combat_tuning() { return combat_tuning_; }
    const RuntimeCombatTuning& combat_tuning() const { return combat_tuning_; }

private:
    uint8_t turn_setting_800c1b64_ = 0;
    uint8_t free_look_800c1b65_ = 0;
    struct SharedLocationRegistration {
        std::shared_ptr<const RuntimeMap> map;
        size_t map_area_index = 0;
        TutorialRuntimeArea area;
    };

    void sync_primary_position_to_compat();
    void sync_primary_position_from_fixed();
    void update_player_motion();
    void integrate_player_motion(bool vertical_motion = true);
    void update_ordinary_player_motion();
    void player_idle_motion_8003cb20();
    bool player_look_entry_80040aec();
    bool player_side_roll_entry_80040764();
    void update_player_side_roll_8003e224();
    void update_player_look_80040224_8003eec0();
    void update_running_player_motion();
    void update_player_contact();
    void update_source_door_event();
    void update_source_door_event0();
    void update_source_post_win_event(const RuntimeInputFrame&);
    void update_source_st02_event4_actors(const SourcePostWinProfile&);
    void update_st03_event8(const RuntimeInputFrame&);
    void update_st03_objects(SourceRngService* rng);
    void spawn_st03_object_set(uint8_t n);
    void release_st03_objects() noexcept;
    void update_st09_trapped_man(size_t slot);
    void update_source_door_objects();
    void write_idx_descriptor(uint16_t idx,uint16_t descriptor);
    std::optional<int16_t> player_packed_cell() const;
    // The shared stage map, also while a door swap points map_ at door_map_.
    const std::shared_ptr<const RuntimeMap>& registry_map() const noexcept {
        return door_map_&&map_.get()==door_map_.get()?door_map_source_:map_;
    }
    void update_airborne_motion();
    bool player_ledge_grab_80040818();
    void update_ledge_motion_8003eb08();
    void release_ledge_8003ee68();
    // Player damage (USA): hit section 0x8003C96C, handler 0x8004174C,
    // action choice 0x80041A44, action 11 0x8003E6B0, action 12 0x8003E860.
    void update_player_hit_8003c96c();
    void player_hit_8004174c();
    void player_hit_action_80041a44(uint32_t packet);
    void update_player_hurt_8003e6b0();
    void update_player_knockdown_8003e860();
    SourceRngService* tick_rng_ = nullptr;     // valid during tick()
    const SourceAngleSteps* actor_angle_steps_ = nullptr;
    bool player_lock_800b55f9_ = false;
    bool game_over_request_ = false;
    void reset_player_contact();
    void update_input_compat(const RuntimeInputFrame& input);
    void update_lock_on(const RuntimeInputFrame& input);
    void spawn_buster_projectile();
    void update_projectiles();
    void update_dialogue(const RuntimeInputFrame& input);
    void update_camera();
    void reset_conditional_spawns();
    void update_conditional_spawns();
    void reset_tutorial_triggers();
    void update_tutorial_triggers();
    void reset_e007_objects();
    void update_e007_objects();
    void reset_e008_objects();
    void update_e008_objects(SourceRngService* rng);
    void update_action_check_800411dc();
    void update_e005_objects(SourceRngService* rng);
    void queue_object_sound(uint16_t id,const std::array<int16_t,3>& position);
    void update_gameplay_camera_target();
    std::optional<size_t> nearest_target_index() const;
    bool apply_active_cutscene_completion();

    // Tutorial registrations share this immutable allocation. Transitions and
    // save restoration only change ownership, never duplicate the map buffers.
    std::shared_ptr<const RuntimeMap> map_;
    TutorialRuntimeArea area_;
    size_t area_index_ = 0; // global location id persisted by L3SV
    size_t map_area_index_ = 0; // local area index inside the active L3MP
    std::unordered_map<size_t,TutorialRuntimeArea> area_registry_;
    std::unordered_map<size_t,SharedLocationRegistration> location_registry_;
    // Cursors borrow bank records. Copies share immutable banks so each copied
    // cursor keeps its own position without borrowing the source session's life.
    std::shared_ptr<const std::vector<MmlMessageFile>> message_banks_;
    L3QolSettings settings_{};
    L3PlayerCompatWork player_{};
    RuntimeVec3i player_position_{};
    RuntimePlayerContact player_contact_{};
    std::optional<uint8_t> player_animation_record_request_;
    std::optional<ReferenceTables> reference_tables_;
    uint16_t hp_=0,hp_max_=0;
    int32_t source_money_800c1b2c_=0;
    uint32_t frame_counter_=0;
    // Fresh subsystem initialization only; area replacement preserves globals.
    // Unported script setters and original pause/cadence remain separate gates.
    ActorDetectionGlobals actor_detection_globals_=initialize_actor_detection_globals_8005c258();
    std::optional<uint8_t> source_stats_selector_;
    SourceAudioQueue source_audio_queue_;
    std::shared_ptr<const SourceEventPollProfile> source_event_profile_;
    std::optional<int8_t> source_event_stage_,source_event_transition_;
    std::optional<int16_t> source_event_hp_,source_event_busy_;
    std::optional<SourceEventWork> source_event_work_;
    SourceEventFlagSnapshot source_event_flags_;
    SourceEventStepResult source_event_result_;
    std::optional<SourceFadeStartupProfile> source_fade_profile_;
    SourceFadeContext source_fade_context_{};
    SourceFadeSchedulerIntentQueue source_fade_intents_{};
    SourceFadeCallbackState source_fade_callback_{};
    std::optional<uint8_t> source_fade_endpoint_hold_;
    std::optional<SourceEventPhase5Profile> source_event_phase5_profile_;
    SourceEventPhase5Context source_event_phase5_context_{};
    SourceEventPhase5ResourceBinding source_event_phase5_resources_{};
    std::optional<SourceEffectDispatchProfile> source_effect_dispatch_profile_;
    std::optional<SourcePropLiftProfile> source_prop_lift_profile_;
    SourcePropForeignGlobals source_prop_foreign_globals_;
    SourceEffectDispatchLease source_effect_dispatch_lease_;
    SourceEventPhase6Context source_event_phase6_context_{};
    const std::array<std::array<uint8_t,2>,6>* scene_e0_uv_frames_=nullptr;
    std::optional<SourceEventHandoffDisplayReceipt> source_handoff_display_;
    SourceSceneActor40InitializerGlobals source_scene_actor40_initializer_globals_{};
    std::optional<SourceLoopSnapshot> source_loop_snapshot_;
    bool source_loop_snapshot_admitted_=false;
    SourceLoopSnapshotStatus source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    SourceEventRandomTapeService source_scene_rng_tape_;
    bool source_scene_rng_constructor_admitted_=false;
    SourceEventRandomTapeStatus source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    SourceMainLoopPads source_main_loop_pads_{};
    bool source_main_loop_pads_bound_=false;
    SourceMainLoopPadResult source_main_loop_pad_result_{};

    std::optional<SourceEventPhase6Profile> source_event_phase6_profile_;
    struct NativeOverlayGeneration {
        uint64_t value;
        NativeOverlayGeneration() noexcept;
        NativeOverlayGeneration(const NativeOverlayGeneration&) noexcept;
        NativeOverlayGeneration(NativeOverlayGeneration&&) noexcept;
        NativeOverlayGeneration& operator=(const NativeOverlayGeneration&) noexcept;
        NativeOverlayGeneration& operator=(NativeOverlayGeneration&&) noexcept;
    } source_event_scene_overlay_generation_;
    SourceEventPlayerKnown source_event_player_known_{};
    SourceEventDriverContext source_event_driver_{};
    SourceEventDriverIntentQueue source_event_driver_intents_{};
    std::optional<uint8_t> source_event_byte_800c1b93_;
    bool source_event_consumers_bound_=false;
    SourceDoorResult source_door_result_{};
    std::optional<SourceDoorRequest> source_door_request_;
    std::optional<SourceDoorRequest> source_exit_request_;   // door event type 1 (walk-through exit), 356C = 0xFF
    uint64_t source_door_generation_=0;
    SourceDoorEvent0 source_door_event0_{};
    // Main phase 3 subphases 3/4 (0x80015C4C, 0x80016D38): with 356C set, fade
    // 0x800C3571 and wait for 0x80098A72 == 0 before the load. 0 idle,
    // 1 fading, 2 done (the black plane holds until the load commits).
    uint8_t source_leave_fade_=0;
    // A scene camera block written directly (no program), e.g. S7 Jim's
    // 0x8001E6C0(0,0,0) + 0x800BC740.. stores, until 0x800A395C = 1.
    std::optional<SourceCameraView> stage_static_camera_;
    SourceFadeType21 source_fade_type21_{};   // door loads (0x3571 = 21)
    const std::array<uint16_t,240>* source_fade_bands_=nullptr;
    uint8_t source_fade_type21_player_06_=0;  // player +6 before case 3's |= 3
    void update_source_fade_type21() noexcept;
    std::array<std::optional<SourcePostWinProfile>,3> source_post_win_profiles_{};   // ST00 event 3, event 2, ST02 event 4
    uint8_t source_stage_visit_800989fc_=0;   // ST02 first-visit byte (0x80100204 increments it)
    SourcePostWinEvent source_post_win_{};
    SourcePostWinStep source_post_win_step_{};
    std::array<St02EventActorWork,5> source_st02_actors_{};
    std::array<St02EventActorTick,5> source_st02_actor_ticks_{};
    St02ActorBankSequence source_st02_sequence_{};
    bool source_st02_banks_tried_=false;
    std::array<St02ActorModel,5> source_st02_models_{};
    std::array<St02ActorModel,2> source_st02_prop_models_{};
    std::optional<St03Event8Profile> st03_event8_profile_;
    St03Event8 st03_event8_{};
    St03Event8Step st03_event8_step_{};
    bool st03_area1_setup_done_=false;
    uint8_t st03_area1_setup_state_=0;   // 0x80100990's byte +4
    uint8_t st03_area2_setup_state_=0;   // 0x80100BF8's byte +4
    std::optional<StageDoorLocks> stage_door_locks_;
    bool stage_door_locks_applied_=false;
    int stage_door_locks_area_=-1;
    uint8_t st09_area0_state_=0;          // 0x80100670 byte +4
    uint8_t st04_area1_state_=0;          // 0x80100890 byte +4
    uint8_t st04_area0_state_=0;          // 0x80100594 byte +4
    uint8_t st0c_area0_state_=0;          // 0x80100ED4 byte +4
    int st03_area_key_=-1;                 // the ST03 area of the last frame (-1: not in ST03)
    bool st03_area_enter_ported_=true;     // the last 0x8010089C area function was ported
    std::optional<uint8_t> st03_area1_object_set_;
    std::array<St03Npc,kSt03ObjectSlots> st03_objects_{};
    std::array<St03NpcTick,kSt03ObjectSlots> st03_object_ticks_{};
    std::array<std::optional<St09TrappedMan>,kSt03ObjectSlots> st09_trapped_{};   // ST09 class 0x13 variant 1
    std::array<St09TrappedManTick,kSt03ObjectSlots> st09_trapped_ticks_{};
    std::optional<St03S6Profile> st03_s6_profile_;
    std::array<std::optional<St03S6Actor>,kSt03ObjectSlots> st03_s6_actors_{};   // Roll v6 / v7, officer v5
    St03Workshop workshop_{};                // main phase 5 (0x800C1B91 = 1)
    bool workshop_requested_=false;
    std::optional<uint16_t> workshop_bank_;
    void spawn_st03_record(const St03ObjectRecord& r,int index=-1);   // index: the pool entry (default: the record slot)
    std::array<std::optional<St04Kid>,kSt03ObjectSlots> st04_kids_{};   // S7 (0x8001EB98 spawns)
    uint8_t st04_area0_byte05_=0;
    uint16_t st03_pressed_psx_mask_=0;
    std::optional<St05Event12Profile> st05_event12_profile_;   // S8a
    std::array<St05Controller,4> st05_controllers_{};          // 0x80137E18 slots 0..3
    uint8_t st05_area0_state_=0;
    std::array<std::optional<St05Actor>,kSt03ObjectSlots> st05_actors_{};   // event 0x0C's Tron / Servbots
    std::optional<St06EventProfile> st06_event_profile_;       // S8b
    std::array<std::optional<St06Guard>,kSt03ObjectSlots> st06_guards_{};
    std::array<std::optional<St06Chaser>,kSt03ObjectSlots> st06_chasers_{};   // event 0x62's Tron / dog
    void update_st06_chaser(size_t i);
    // S8d (source_st05_s8d.h): Tron behind the pole, the dog, event 5.
    std::optional<St05Event5Profile> st05_event5_profile_;
    std::array<std::optional<St05PoleTron>,kSt03ObjectSlots> st05_pole_trons_{};
    std::array<std::optional<St05Dog>,kSt03ObjectSlots> st05_dogs_{};
    std::optional<size_t> st05_tron_slot_, st05_dog_slot_;
    bool st05_event_busy_=false;   // 0x800C4C48 = 1 / 0x800C4C49 = 255 (the actors' handlerless event)
    void spawn_st05_tron_dog();    // 0x801016F0
    void update_st05_pole_tron(size_t i);
    void update_st05_dog(size_t i);
    // S9 (source_st03_s9.h): Roll, class 5 v2, in ST03 area 2's sets 12..15.
    std::array<std::optional<St03RollV2>,kSt03ObjectSlots> st03_roll_v2_{};
    void update_st03_roll_v2(size_t i);
    std::array<std::optional<St04RollV1>,kSt03ObjectSlots> st04_roll_v1_{};   // S9: ST04 set 3's Roll (flag 0xF)
    void update_st04_roll_v1(size_t i);
    // S9 (source_st05_s9.h): ST05 area 1, event 0x0E scene 1, Roll class 5 v3.
    std::optional<St05Event14Profile> st05_event14_profile_;
    St05Event14Tasks st05_event14_tasks_{};
    uint8_t st05_area1_state_=0;
    std::array<std::optional<St05RollV3>,kSt03ObjectSlots> st05_roll_v3_{};
    void update_st05_event14(const RuntimeInputFrame& in);
    void update_st05_roll_v3(size_t i);
    // S10 (source_st05_s10.h): area 1 states 2..5, event 6.
    std::optional<St05Event6Profile> st05_event6_profile_;
    St05Event6 st05_event6_{};
    void update_st05_event6(const RuntimeInputFrame& in);
    // S10 tanks (source_st05_tanks.h).
    std::optional<St05TankData> st05_tank_data_;
    std::array<std::optional<St05Tank>,kSt03ObjectSlots> st05_tanks_{};
    std::array<SourceHitProxyTarget,kSt03ObjectSlots> st05_tank_hit_targets_{};
    std::vector<TankProxyRequest> st05_tank_proxy_requests_;
    void update_st05_tank(size_t i);
    void spawn_st05_mech();
    void update_st05_mech(size_t i);
    std::optional<St05Mech> st05_mech_;
    std::optional<size_t> st05_mech_slot_;
    bool st05_mech_pending_=false;   // event 6 ended: allocate on the next object update (after the EBD swap)
    uint8_t st05_mech_wait_=0;
    std::array<SourceHitProxyTarget,9> st05_mech_hit_targets_{};
    std::vector<MechProxyRequest> st05_mech_proxy_requests_;
    // The mech's shots (item class 1) and whether each hit last tick (+0xBC & 0x02000000).
    struct St05MechShotRuntime { St05ItemShot s; bool hit = false; double min_d2 = 1e18; uint16_t ticks = 0; bool hit_ever = false; };
    std::vector<St05MechShotRuntime> st05_mech_shots_;
    std::vector<St05MechShotEnd> st05_mech_shot_ends_;
    void update_st05_mech_shots();
    // Per-tank cursors. Model_work_init selects the class 1A variant by tank index.
    struct RiderAnim {
        uint8_t request=0xff;
        ActorSequenceCursor cursor{};
        void tick(const St02ActorModel&, uint8_t);
        const ActorPoseResource* pose(const St02ActorModel&) const noexcept;
    };
    std::array<St02ActorModel,4> st05_rider_models_{};
    St02ActorModel st05_hop_model_, st05_key_model_;
    ActorPoseResource st05_key_rest_{};
    void load_st05_companions(size_t& budget, uint8_t variant);
    struct St05RiderRuntime {
        St05Rider r;
        std::array<int16_t,3> pos{}, hop_pos{};
        uint16_t tank_heading=0;
        int16_t floor_y=0;
        RiderAnim rider, hop;
    };
    std::array<std::optional<St05RiderRuntime>,kSt03ObjectSlots> st05_riders_{};
    struct St05KeyRuntime {
        St05Key k;
        std::array<int16_t,3> pos{};
        std::array<int32_t,3> fixed{};
        int16_t floor_y=-1;
        bool live=false;
    };
    std::optional<St05KeyRuntime> st05_key_;
    St05KeyPass st05_key_pass_{};
    uint8_t st05_shooter_=0;   // 0x80138024
    // Class-46 rider bullets (0x80126940 with +3 & 0x40): 16.16 position and per-tick velocity (CANDIDATE flight).
    struct St05Bullet { std::array<int32_t,3> pos{}; std::array<int32_t,3> vel{}; int16_t life = 0; };
    std::vector<St05Bullet> st05_bullets_;
    void update_st05_bullets();
    void update_st05_riders_and_key();
    void apply_st05_s8d_tick(size_t i,const St05S8dTick& x);
    void update_st05_event5(const RuntimeInputFrame& in);
    std::array<St06Controller,3> st06_controllers_{};
    uint8_t st06_area_state_=0;                                 // 0x80100804 / 0x80100924 byte +4
    std::optional<uint8_t> st06_talker_;                        // event 0x0B +0x0A
    void update_st06_event(const RuntimeInputFrame& in);
    void update_st06_guard(size_t i);
    void update_st05_actor(size_t i);                               // 0x80106CCC byte +4
    void update_st05_event12(const RuntimeInputFrame& in);   // 0x80100594's byte +5 (1 = not sneaking)
    void update_st04_kid(size_t i);
    void update_st03_s6_actor(size_t i);
    void update_st03_s6_event(const RuntimeInputFrame& in);
    void update_st03_workshop();
    std::vector<std::array<int16_t,2>> field_enemies_;   // live class-20 actors (x, z), from the actor runtime
    std::array<St02ActorModel,kSt03ObjectSlots> st03_object_models_{};
    std::array<uint8_t,kSt03ObjectSlots> st03_model_class_{};
    // Family-0x60 slots (the police car 60/0E): a static mesh and its rest pose.
    std::array<std::optional<ActorPoseResource>,kSt03ObjectSlots> st03_static_pose_{};
    std::array<const ActorAnimationRequestCache*,kSt03ObjectSlots> st03_object_current_{};
    std::array<ActorSequenceCursor,kSt03ObjectSlots> st03_object_cursor_{};
    uint32_t st03_npc_seed_=0;
    bool st03_talk_active_=false;              // 0x800987B0 for an NPC talk
    uint32_t st03_rng_rejected_=0;             // shared-RNG draws the service refused (seed not advanced)
    std::function<bool(const RuntimeSaveState&)> save_writer_;
    uint8_t save_screen_frames_=0;             // main phase 6 stand-in
    bool save_screen_host_=false,save_screen_open_=false;
    std::optional<MessageRef> window_talk_request_;bool window_talk_open_=false;
    int save_result_=0;
    std::optional<size_t> player_check_npc_;   // player +0x184 when it names an ST03 scene object   // CANDIDATE: 0x8007FE50's seed and caller order are not modelled
    std::optional<SourcePostWinHandoff> source_post_win_handoff_;
    uint64_t source_post_win_generation_=0;
    uint8_t stage_=0;
    std::optional<uint32_t> source_post_win_cd_;
    bool source_post_win_cd_done_=false;
    std::vector<SourceDoorObject> source_door_objects_;
    // Copy-on-write map for the door objects' IDX descriptor swaps; map_
    // points at it while a swap is live in this area.
    std::shared_ptr<RuntimeMap> door_map_;
    std::shared_ptr<const RuntimeMap> door_map_source_;
    uint32_t idx_descriptor_generation_=0;
    std::optional<SourceEventPhase2Package> source_event_phase2_package_;
    SourceEventPhase2Context source_event_phase2_context_{};
    SourceEventCommandQueue source_event_commands_{};
    SourceEventPhase2IntentQueue source_event_phase2_intents_{};
    bool source_event_phase2_bound_=false;
    std::optional<SourceEventCommandPackage> source_event_command_package_;
    SourceEventCommandContext source_event_command_context_{};
    SourceEventCommandInputs source_event_cd_inputs_{};
    SourceEventCommandResult source_event_command_result_{};
    SourceEventCdMixQueue source_event_cd_mix_intents_{};
    bool source_event_command_bound_=false;


    std::vector<RuntimeTarget> targets_;
    std::vector<RuntimeProjectile> projectiles_;
    uint32_t next_projectile_serial_=1;
    std::optional<size_t> locked_target_index_;
    RuntimeCombatTuning combat_tuning_{};
    bool candidate_combat_enabled_=true;
    RuntimeCameraState camera_{};
    SourceGameplayCamera source_gameplay_camera_{};
    RuntimeDialogueState dialogue_{};
    std::optional<MmlMessageRuntimeCursor> dialogue_cursor_;
    DialogueHistory history_{};
    std::optional<MessageRef> objective_;
    std::vector<RuntimeAuxTrigger> aux_triggers_;
    std::array<uint8_t,kL3StoryFlagBytes> story_flags_{};
    StageObjectList conditional_spawn_objects_;
    std::vector<uint32_t> conditional_spawn_flags_; // record +20, parallel to the objects
    std::optional<size_t> conditional_spawn_pending_;
    int8_t conditional_spawn_qualifier_ = -1;
    std::shared_ptr<const TutorialTriggerCatalog> tutorial_catalog_;
    SourceTutorialTriggers tutorial_triggers_;
    std::vector<SourceE007Object> e007_objects_;
    std::vector<SourceE008Object> e008_objects_;
    std::vector<uint8_t> e008_slots_;
    std::array<SourceHitProxyTarget,2> e008_hit_targets_{};
    std::vector<E008ProxyRequest> e008_proxy_requests_;
    std::optional<size_t> player_check_target_;
    std::vector<E005Box> e005_boxes_;
    uint32_t e005_revision_ = 0xFFFFFFFFu;
    std::vector<E005ProxyRequest> e005_proxy_requests_;
    std::vector<E005RewardRequest> e005_rewards_;
    std::vector<E0EffectRequest> e0_effects_;
    uint16_t player_check_distance_ = 0;
    bool tutorial_triggers_active_ = false;
    TutorialTriggerTick tutorial_trigger_tick_{};
    std::vector<std::array<int16_t,2>> tutorial_class20_xz_;
    uint32_t tutorial_pause_mode_ = 0;
    std::vector<uint32_t> tutorial_voice_requests_;
    bool conditional_spawn_active_ = false;
    uint32_t conditional_spawn_revision_ = 0;
    std::unordered_map<uint32_t,RuntimeCutsceneCompletionContract> cutscene_contracts_;
    std::optional<uint32_t> active_cutscene_id_;
    uint16_t cutscene_skip_hold_frames_ = 0;
};

} // namespace l3
