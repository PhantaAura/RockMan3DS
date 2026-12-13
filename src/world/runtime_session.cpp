#include "legends3ds/runtime_session.h"
#include "legends3ds/class20_03_behavior.h"
#include "legends3ds/class40_02_boss.h"
#include "legends3ds/source_scene_view.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace l3 {
namespace {
// RuntimeSession and renderer receipts are serviced on the single engine
// thread. This process-wide nonce is not copied or reset by session assignment,
// profile rebinding, reconstruction at the same address, or save/area loads.
uint64_t scene_overlay_serial=0;
uint64_t mint_scene_overlay_serial() noexcept {
    if(scene_overlay_serial==std::numeric_limits<uint64_t>::max())return 0;
    return ++scene_overlay_serial;
}
uint16_t rd16w(const L3PlayerCompatWork& w,size_t o){return uint16_t(w.bytes[o]|(uint16_t(w.bytes[o+1])<<8));}
void wr16w(L3PlayerCompatWork& w,size_t o,uint16_t v){w.bytes[o]=uint8_t(v);w.bytes[o+1]=uint8_t(v>>8);}
void wr32w(L3PlayerCompatWork& w,size_t o,int32_t v){uint32_t u=static_cast<uint32_t>(v);for(int i=0;i<4;++i)w.bytes[o+i]=uint8_t(u>>(i*8));}
int32_t rd32w(const L3PlayerCompatWork& w,size_t o){uint32_t u=0;for(int i=0;i<4;++i)u|=uint32_t(w.bytes[o+i])<<(i*8);return static_cast<int32_t>(u);}
int16_t rds16w(const L3PlayerCompatWork& w,size_t o){return static_cast<int16_t>(rd16w(w,o));}
int32_t lerp_i32(int32_t a,int32_t b,uint32_t n,uint32_t d){if(d==0)return b;return a+int32_t((int64_t(b-a)*n)/d);}
RuntimeVec3i lerp_vec(const RuntimeVec3i&a,const RuntimeVec3i&b,uint32_t n,uint32_t d){return {lerp_i32(a.x,b.x,n,d),lerp_i32(a.y,b.y,n,d),lerp_i32(a.z,b.z,n,d)};}
int64_t dist2(const RuntimeVec3i&a,const RuntimeVec3i&b){const int64_t dx=int64_t(a.x)-b.x,dy=int64_t(a.y)-b.y,dz=int64_t(a.z)-b.z;return dx*dx+dy*dy+dz*dz;}
int64_t dist2_xz(const RuntimeVec3i&a,const RuntimeVec3i&b){const int64_t dx=int64_t(a.x)-b.x,dz=int64_t(a.z)-b.z;return dx*dx+dz*dz;}
uint32_t args_u32le(const std::vector<uint8_t>&a){return a.size()>=4?uint32_t(a[0])|(uint32_t(a[1])<<8)|(uint32_t(a[2])<<16)|(uint32_t(a[3])<<24):0u;}
}

RuntimeSession::RuntimeSession(RuntimeMap map,TutorialRuntimeArea area,std::vector<MmlMessageFile> banks,L3QolSettings settings)
    :map_(std::make_shared<const RuntimeMap>(std::move(map))),area_(std::move(area)),area_index_(area_.area_index),map_area_index_(area_.area_index),message_banks_(std::make_shared<const std::vector<MmlMessageFile>>(std::move(banks))),settings_(settings){
    l3_qol_settings_sanitize(&settings_);
    area_registry_.emplace(area_index_,area_);
    location_registry_.emplace(area_index_,SharedLocationRegistration{map_,map_area_index_,area_});
    reset_conditional_spawns();reset_tutorial_triggers();
    initialize_source_audio_queue_80019e14(source_audio_queue_);
    reset_player({},0,100,100);
}
RuntimeSession::NativeOverlayGeneration::NativeOverlayGeneration() noexcept:value(mint_scene_overlay_serial()){}
RuntimeSession::NativeOverlayGeneration::NativeOverlayGeneration(const NativeOverlayGeneration&) noexcept:value(mint_scene_overlay_serial()){}
RuntimeSession::NativeOverlayGeneration::NativeOverlayGeneration(NativeOverlayGeneration&&) noexcept:value(mint_scene_overlay_serial()){}
RuntimeSession::NativeOverlayGeneration& RuntimeSession::NativeOverlayGeneration::operator=(const NativeOverlayGeneration&) noexcept {
    value=mint_scene_overlay_serial();return *this;
}
RuntimeSession::NativeOverlayGeneration& RuntimeSession::NativeOverlayGeneration::operator=(NativeOverlayGeneration&&) noexcept {
    value=mint_scene_overlay_serial();return *this;
}

RuntimeSession& RuntimeSession::operator=(const RuntimeSession& other){
    static_assert(std::is_nothrow_move_assignable<RuntimeSession>::value,
                  "prepared session copy publication must not allocate");
    if(this!=&other){RuntimeSession prepared(other);*this=std::move(prepared);}
    return *this;
}

void RuntimeSession::set_turn_setting_800c1b64(uint8_t value){
    turn_setting_800c1b64_=uint8_t(value?1:0);
    l3_pl00_install_control_profile_800425fc(&player_,turn_setting_800c1b64_);
}

void RuntimeSession::reset_player(RuntimeVec3i p,uint16_t yaw,uint16_t hp,uint16_t hpmax){
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_loop_snapshot_admitted_=false;
    source_loop_snapshot_status_=source_loop_snapshot_?SourceLoopSnapshotStatus::NeedsConstructorReceipt:SourceLoopSnapshotStatus::Disabled;
    source_event_phase6_context_.scratch_half_1f800002.reset();
    source_scene_actor40_initializer_globals_={};
    source_event_player_known_={};source_event_consumers_bound_=false;
    source_event_phase2_bound_=false;source_event_command_bound_=false;
    player_={}; player_position_=p; hp_max_=hpmax?hpmax:1; hp_=std::min(hp,hp_max_);
    source_gameplay_camera_={};
    wr16w(player_,0x56,yaw&0x0FFFu);
    // 0x8003BF2C: control profile 0x800C1B64 (OPTION Turn; table 0x8008A04C).
    l3_pl00_install_control_profile_800425fc(&player_,turn_setting_800c1b64_);
    player_.bytes[0x08]=1; player_.bytes[0x09]=0; player_.bytes[0x0A]=0;
    // 0x8003C7E0/0x8003C840: the player init stores +0x175 = 7 (shot enable
    // bit 0 plus bits 1/2 that the fire input 0x80040B68 requires). Measured 7
    // in the psxrecomp oracle at first tutorial control.
    player_.bytes[0x175]=7;
    l3_pl00_shot_enable_on(&player_); sync_primary_position_to_compat();
    reset_player_contact();
    locked_target_index_.reset(); projectiles_.clear(); frame_counter_=0; aux_triggers_.clear(); source_st02_actors_={}; source_st02_actor_ticks_={}; source_st02_sequence_={}; source_st02_banks_tried_=false; source_st02_models_={}; source_st02_prop_models_={}; st03_event8_={}; st03_event8_step_={}; st03_area1_setup_done_=false; st03_area1_setup_state_=0; st03_area_key_=-1; st03_area_enter_ported_=true; st0c_area0_state_=0; st04_area0_state_=0; st04_area1_state_=0; st09_area0_state_=0; st03_area1_object_set_.reset(); st03_objects_={}; st03_object_ticks_={}; st09_trapped_={}; st09_trapped_ticks_={}; field_enemies_.clear(); st03_object_models_={}; st03_static_pose_={}; st03_object_current_.fill(nullptr); st03_npc_seed_=0; st03_talk_active_=false; player_check_npc_.reset();
    release_st03_objects();
    source_door_event0_={};source_door_objects_.clear();
    update_gameplay_camera_target(); camera_.current=camera_.target;
}

bool RuntimeSession::recover_player_position_diagnostic(RuntimeVec3i p){
    for(const int32_t coordinate:{p.x,p.y,p.z})
        if(coordinate<std::numeric_limits<int16_t>::min() ||
           coordinate>std::numeric_limits<int16_t>::max())return false;
    if(!map_ || !runtime_map_find_cell(*map_,map_area_index_,p.x,p.z))return false;
    player_position_=p;sync_primary_position_to_compat();
    l3_pl00_snapshot_collision_pose(&player_);
    // The preceding contact observation described the abandoned position.
    // Preserve the retail work state; the next admitted contact query replaces
    // this diagnostic observation without inventing a motion-state reset.
    player_contact_={};
    return true;
}

bool RuntimeSession::seed_player_replay_diagnostic(const RuntimePlayerReplaySeed& s){
    const auto action=s.state[1],phase=s.state[2];
    const bool known_phase=((action==0||action==1||action==4)&&phase<=1) ||
                           (action==2&&phase<=6) || (action==7&&phase<=5) || (action==8&&phase<=7);
    if(s.state[0]!=1 || !known_phase ||
       s.direction<0 || s.direction>3 || s.previous_direction<0 || s.previous_direction>3 ||
       s.yaw>0xFFF)return false;
    const std::array<int32_t,3> short_position{{s.position.x,s.position.y,s.position.z}};
    for(size_t i=0;i<3;++i){
        if(short_position[i]<-32768||short_position[i]>32767||
           reference_fixed_to_short_80030150(s.fixed_position[i])!=short_position[i])return false;
    }
    reset_player(s.position,s.yaw,hp_,hp_max_);
    for(size_t i=0;i<3;++i){
        wr32w(player_,0x1C+i*4,s.fixed_position[i]);
        player_.bytes[0x08+i]=s.state[i];
        wr16w(player_,0x44+i*2,static_cast<uint16_t>(s.velocity_work[i]));
    }
    player_.bytes[0x0B]=s.work_0b;player_.bytes[0x74]=s.contact_state;
    player_.bytes[0xAC]=s.animation_request;player_.bytes[0xAD]=s.animation_request;
    player_.bytes[0x112]=static_cast<uint8_t>(s.direction);
    player_.bytes[0x113]=static_cast<uint8_t>(s.previous_direction);
    wr16w(player_,0x116,static_cast<uint16_t>(s.direction_yaw_offset));
    wr16w(player_,0xB4,static_cast<uint16_t>(s.turn_accumulator));
    submit_player_animation_record(s.animation_request,s.animation_pose,s.animation_countdown,
                                   s.animation_record_byte2,s.animation_signed_control);
    l3_pl00_snapshot_collision_pose(&player_);
    update_gameplay_camera_target();camera_.current=camera_.target;
    return true;
}

void RuntimeSession::set_area(size_t idx,TutorialRuntimeArea area){
    register_area(idx,std::move(area));
    if(!transition_to_area(idx,player_position_,player_yaw())) throw std::runtime_error("registered tutorial area transition failed");
}
void RuntimeSession::register_area(size_t idx,TutorialRuntimeArea area){
    if(idx>=map_->areas.size()) throw std::out_of_range("tutorial area index outside current map");
    area.area_index=idx;
    TutorialRuntimeArea registry_area=area;
    SharedLocationRegistration location{registry_map(),idx,std::move(area)};
    static_assert(std::is_nothrow_move_assignable<TutorialRuntimeArea>::value &&
                  std::is_nothrow_move_assignable<SharedLocationRegistration>::value,
                  "area registration publication must not allocate");
    auto registered=area_registry_.find(idx);
    const bool inserted=registered==area_registry_.end();
    if(inserted)registered=area_registry_.emplace(idx,std::move(registry_area)).first;
    try {
        auto destination=location_registry_.find(idx);
        if(destination==location_registry_.end())location_registry_.emplace(idx,std::move(location));
        else destination->second=std::move(location);
    } catch(...) {
        if(inserted)area_registry_.erase(registered);
        throw;
    }
    if(!inserted)registered->second=std::move(registry_area);
}
bool RuntimeSession::has_registered_area(size_t idx)const{return area_registry_.find(idx)!=area_registry_.end();}
const TutorialRuntimeArea* RuntimeSession::registered_area(size_t idx)const{
    const auto it=location_registry_.find(idx);
    if(it==location_registry_.end() || it->second.map!=registry_map() || it->second.map_area_index!=idx)return nullptr;
    return &it->second.area;
}
bool RuntimeSession::transition_to_area(size_t idx,RuntimeVec3i p,uint16_t yaw){return transition_to_location(idx,p,yaw);}
void RuntimeSession::register_location(size_t id,RuntimeMap map,size_t map_area,TutorialRuntimeArea area){
    if(id>0xFFFFu)throw std::out_of_range("runtime location id exceeds save format");
    if(map_area>=map.areas.size())throw std::out_of_range("runtime location map area out of range");
    area.area_index=map_area;
    location_registry_[id]=SharedLocationRegistration{std::make_shared<const RuntimeMap>(std::move(map)),map_area,std::move(area)};
}
bool RuntimeSession::has_registered_location(size_t id)const{return location_registry_.find(id)!=location_registry_.end();}
bool RuntimeSession::unregister_location(size_t id){
    if(id==area_index_)return false;
    auto it=location_registry_.find(id);if(it==location_registry_.end())return false;
    location_registry_.erase(it);
    area_registry_.erase(id);
    return true;
}
size_t RuntimeSession::release_inactive_locations(){
    size_t removed=0;
    for(auto it=location_registry_.begin();it!=location_registry_.end();){
        if(it->first==area_index_){++it;continue;}
        it=location_registry_.erase(it);++removed;
    }
    for(auto it=area_registry_.begin();it!=area_registry_.end();){
        if(it->first==area_index_){++it;continue;}
        it=area_registry_.erase(it);
    }
    return removed;
}
size_t RuntimeSession::replace_map_area_ebd(size_t map_area,const EbdDirectory& ebd){
    size_t n=0;
    for(auto& kv:location_registry_)if(kv.second.map_area_index==map_area){kv.second.area.ebd=ebd;++n;}
    if(map_area_index_==map_area)area_.ebd=ebd;
    return n;
}
size_t RuntimeSession::respawn_area_c0_objects() noexcept{
    if(stage_!=0)return 0;
    std::array<std::array<uint8_t,20>,16> c0{};size_t n=0;
    for(const auto& record:area_.flow.objects.records)
        if((record.raw[1]&0xE0u)==0xC0u&&n<c0.size())
            std::copy(record.raw.begin(),record.raw.begin()+20,c0[n++].begin());
    return respawn_area_c0_records(source_event_phase5_context_.pool_c0,c0.data(),n);
}
bool RuntimeSession::transition_to_location(size_t id,RuntimeVec3i p,uint16_t yaw){
    auto it=location_registry_.find(id);if(it==location_registry_.end())return false;
    // The stage/work copy can allocate. Complete it before changing identity,
    // collision ownership or queued event state; moving the prepared area is
    // allocation-free with the containers used by TutorialRuntimeArea.
    static_assert(std::is_nothrow_move_assignable<TutorialRuntimeArea>::value,
                  "area transition commit must not allocate");
    TutorialRuntimeArea next_area=it->second.area;
    area_=std::move(next_area);area_index_=id;map_=it->second.map;map_area_index_=it->second.map_area_index;
    // Door objects belong to the outgoing area; its IDX swaps go with it.
    if(door_map_)++idx_descriptor_generation_;
    source_door_objects_.clear();door_map_.reset();
    player_position_=p;wr16w(player_,0x56,yaw&0x0FFFu);sync_primary_position_to_compat();
    reset_player_contact();
    source_gameplay_camera_={};
    // Area-local metadata must be rebound to the new source stage. Global
    // event work survives; unknown transition/busy values cannot be inferred
    // from this native diagnostic transition succeeding.
    source_event_profile_.reset();source_event_stage_.reset();
    source_event_transition_.reset();source_event_busy_.reset();source_event_result_={};
    source_door_request_.reset();source_exit_request_.reset();source_door_result_={};source_leave_fade_=0;stage_static_camera_.reset();
    source_fade_type21_={};source_fade_bands_=nullptr;
    source_fade_profile_.reset();source_fade_context_={};source_fade_intents_={};
    source_fade_callback_={};source_fade_endpoint_hold_.reset();
    source_effect_dispatch_lease_.invalidate();source_effect_dispatch_profile_.reset();source_prop_lift_profile_.reset();invalidate_source_prop_foreign_globals(source_prop_foreign_globals_);source_event_phase5_profile_.reset();source_event_phase5_context_={};source_event_phase5_resources_={};source_event_phase6_context_={};source_handoff_display_.reset();source_scene_actor40_initializer_globals_={};source_event_phase6_profile_.reset();
    // The area loader spawns the new area's family-C0 palette objects
    // (0x8002ED6C): tutorial areas 1-3 run C0/04 timelines on CLUT rows
    // 48..51, area 4 a C0/01. Only ST00's C0 timelines are cooked.
    (void)respawn_area_c0_objects();
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_loop_snapshot_.reset();source_loop_snapshot_admitted_=false;source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    // Retained transport receipts and descriptors belong to the outgoing
    // stage. Publish their invalidation only after fallible preparation; a
    // rejected transition must preserve the active owner's pending request.
    source_event_phase2_package_.reset();source_event_command_package_.reset();
    source_event_phase2_bound_=false;source_event_phase2_context_={};
    source_event_commands_={};source_event_phase2_intents_={};
    source_event_command_bound_=false;source_event_command_context_={};
    source_event_cd_inputs_={};source_event_command_result_={};source_event_cd_mix_intents_={};
    reset_conditional_spawns();reset_tutorial_triggers();
    locked_target_index_.reset();targets_.clear();projectiles_.clear();aux_triggers_.clear();stop_dialogue();
    dialogue_={};active_cutscene_id_.reset();cutscene_skip_hold_frames_=0;
    camera_.owner=RuntimeCameraOwner::Gameplay;camera_.transition_frame=camera_.transition_frames=0;
    update_gameplay_camera_target();camera_.current=camera_.target;return true;
}
void RuntimeSession::set_objective(std::optional<MessageRef> o){objective_=o;}
void RuntimeSession::set_reference_tables(ReferenceTables tables){reference_tables_=std::move(tables);}
void RuntimeSession::register_target(RuntimeTarget t){targets_.push_back(t);}
void RuntimeSession::clear_targets(){targets_.clear();locked_target_index_.reset();}
std::optional<uint32_t> RuntimeSession::locked_target_id()const{if(!locked_target_index_||*locked_target_index_>=targets_.size())return std::nullopt;return targets_[*locked_target_index_].id;}
RuntimeVec3i RuntimeSession::player_position()const{return player_position_;}
uint16_t RuntimeSession::player_yaw()const{return rd16w(player_,0x56)&0x0FFFu;}

void RuntimeSession::sync_primary_position_to_compat(){
    // Initialize both mirrors. During motion, the original-style 16.16 values at
    // +0x1C/+0x20/+0x24 remain authoritative so fractional movement is retained.
    wr16w(player_,0x14,uint16_t(int16_t(player_position_.x)));
    wr16w(player_,0x16,uint16_t(int16_t(player_position_.y)));
    wr16w(player_,0x18,uint16_t(int16_t(player_position_.z)));
    wr32w(player_,0x1C,static_cast<int32_t>(int64_t(player_position_.x)*65536ll));
    wr32w(player_,0x20,static_cast<int32_t>(int64_t(player_position_.y)*65536ll));
    wr32w(player_,0x24,static_cast<int32_t>(int64_t(player_position_.z)*65536ll));
}

void RuntimeSession::sync_primary_position_from_fixed(){
    const int32_t fx=rd32w(player_,0x1C),fy=rd32w(player_,0x20),fz=rd32w(player_,0x24);
    const int16_t x=reference_fixed_to_short_80030150(fx);
    const int16_t y=reference_fixed_to_short_80030150(fy);
    const int16_t z=reference_fixed_to_short_80030150(fz);
    wr16w(player_,0x14,static_cast<uint16_t>(x));
    wr16w(player_,0x16,static_cast<uint16_t>(y));
    wr16w(player_,0x18,static_cast<uint16_t>(z));
    player_position_={x,y,z};
}

void RuntimeSession::update_input_compat(const RuntimeInputFrame& in){
    const uint16_t previous=rd16w(player_,0x11C);
    wr16w(player_,0x11C,in.held_psx_mask);
    wr16w(player_,0x11E,uint16_t((in.held_psx_mask & uint16_t(~previous))|in.pressed_psx_mask));
}

void RuntimeSession::reset_player_contact(){
    player_contact_={};
    player_animation_record_request_.reset();
    wr16w(player_,0x46,0);player_.bytes[0x74]=0;
    if(player_.bytes[0x09]==7 || player_.bytes[0x09]==8){
        player_.bytes[0x09]=0;player_.bytes[0x0A]=0;
        wr16w(player_,0x44,0);wr16w(player_,0x48,0);wr16w(player_,0xB4,0);
        l3_pl00_anim_request_80041ddc(&player_,0,0,1);l3_pl00_shot_enable_on(&player_);
    }
    l3_pl00_snapshot_collision_pose(&player_);
}

bool RuntimeSession::submit_player_animation_record(uint8_t request,uint8_t pose,
                                                    uint8_t countdown,uint8_t byte2,
                                                    int8_t control){
    if(player_.bytes[0xAC]!=request)return false;
    player_.bytes[0xA4]=pose;player_.bytes[0xA5]=countdown;
    player_.bytes[0xA6]=byte2;player_.bytes[0xA7]=static_cast<uint8_t>(control);
    player_animation_record_request_=request;
    return true;
}

void RuntimeSession::integrate_player_motion(bool vertical_motion){
    if(!reference_tables_)return;
    // 0x80041E90 temporarily subtracts +116 from yaw around 0x8002FEA4.
    const uint16_t motion_yaw=uint16_t(player_yaw()-rd16w(player_,0x116))&0xFFFu;
    const auto d=reference_player_motion_delta(*reference_tables_,motion_yaw,
                                               rds16w(player_,0x44),vertical_motion?rds16w(player_,0x46):0,rds16w(player_,0x48));
    // Preserve MIPS 32-bit addition wrap, avoiding signed-overflow UB on host.
    wr32w(player_,0x1C,static_cast<int32_t>(uint32_t(rd32w(player_,0x1C))+uint32_t(d.dx_fixed)));
    wr32w(player_,0x20,static_cast<int32_t>(uint32_t(rd32w(player_,0x20))+uint32_t(d.dy_fixed)));
    wr32w(player_,0x24,static_cast<int32_t>(uint32_t(rd32w(player_,0x24))+uint32_t(d.dz_fixed)));
    sync_primary_position_from_fixed();
}

void RuntimeSession::update_airborne_motion(){
    // Exact normal direction-0 subset of 0x8003E068. Rotation/strafe use the
    // existing installed profile and retail turn helper. Other action owners
    // remain outside this partial jump-state translation.
    const uint16_t held=rd16w(player_,0x11C);
    const uint16_t forward_pair=rd16w(player_,0x144),positive=rd16w(player_,0x146);
    const uint16_t strafe_pair=rd16w(player_,0x148),negative=rd16w(player_,0x14A);
    const uint16_t f_hit=held&forward_pair,s_hit=held&strafe_pair;
    if(f_hit && f_hit!=forward_pair){
        const int value=rds16w(player_,0x44)+((held&positive)?0x28:-0x28);
        wr16w(player_,0x44,static_cast<uint16_t>(static_cast<int16_t>(std::clamp(value,-0x280,0x280))));
    }
    if(s_hit==strafe_pair&&s_hit)wr16w(player_,0x48,0);
    else if(s_hit){
        const int value=rds16w(player_,0x48)+((held&negative)?-0x20:0x20);
        wr16w(player_,0x48,static_cast<uint16_t>(static_cast<int16_t>(std::clamp(value,-0x100,0x100))));
    }
    l3_pl00_turn_pair_80042044(&player_,4,0x20);
    integrate_player_motion();
    // The source tests last-frame collision state here. Current-frame contact
    // is resolved later, preserving its one-update landing handoff.
    if(player_.bytes[0x74]==0){
        l3_pl00_anim_request_80041ddc(&player_,player_.bytes[0x09]==7?19u:22u,0,1);
        player_.bytes[0x09]=8;player_.bytes[0x0A]=6;
    }
}

namespace {
// 0x80048EA4(point, NULL bounds, dy 0, class): the floor under a point.
std::optional<int32_t> ledge_point_floor(const RuntimeMap& map,size_t area,const L3PlayerCompatWork& work,
                                         int32_t x,int32_t y,int32_t z){
    L3PlayerCompatWork probe=work;
    const auto put=[&](size_t at,int32_t v){const auto u=uint16_t(v);probe.bytes[at]=uint8_t(u);probe.bytes[at+1]=uint8_t(u>>8);};
    put(0x14,x);put(0x16,y);put(0x18,z);put(0x2E,y);
    const auto f=runtime_player_floor_query(map,area,probe,RetailPlayerBounds{0,0,0,0,0,0});
    if(f.status==RuntimeContactStatus::Unsupported||f.unsupported_primitives)return {};
    return f.floor_y?int32_t(*f.floor_y):32767;
}
} // namespace

bool RuntimeSession::player_ledge_grab_80040818(){
    // USA 0x80040818: falling past a ledge top that is 0x68..0x98 above the
    // feet, with a wall within 0x40 in the facing quadrant and the same floor
    // height at both bounds corners just past that wall.
    if(!map_||player_.bytes[0x74]==0||rds16w(player_,0x46)<=0)return false;
    const RetailPlayerBounds b{};
    const int32_t x=rds16w(player_,0x14),y=rds16w(player_,0x16),z=rds16w(player_,0x18);
    const auto under=runtime_player_floor_query(*map_,map_area_index_,player_,b);
    const int32_t floor=under.floor_y?int32_t(*under.floor_y):32767;
    if(y>floor-0x30-b.y1)return false;
    const int32_t q=(int32_t(rds16w(player_,0x56))-rds16w(player_,0x116)+0x200)>>10;
    const auto wall=runtime_player_wall_800497cc(*map_,map_area_index_,player_,b,unsigned(q)&3u);
    if(wall.status!=RuntimeContactStatus::SourceBackedPartial)return false;
    const auto s16=[](int32_t v){return int32_t(int16_t(uint16_t(v)));};
    int32_t dx=0,dz=0,dist=0,p1x=x+b.x0,p2x=x+b.x1,p1z=z+b.z0,p2z=z+b.z1;
    if((q&1)==0){
        dist=wall.wall-z;dz=s16(dist);
        p1z=p2z=s16(z+((q&2)?b.z1+1:b.z0-1)+dz);
    }else{
        dist=wall.wall-x;dx=s16(dist);
        p1x=p2x=s16(x+((q&2)?b.x1+1:b.x0-1)+dx);
    }
    if(std::abs(dist)>=0x41)return false;
    const auto top1=ledge_point_floor(*map_,map_area_index_,player_,s16(p1x),s16(y-0x98),s16(p1z));
    const auto top2=ledge_point_floor(*map_,map_area_index_,player_,s16(p2x),s16(y-0x98),s16(p2z));
    if(!top1||!top2||*top1!=*top2)return false;
    const int32_t top=*top1;
    if(!(top<y-0x68 && y-0x98<top))return false;
    // Only raw X/Z move; fixed +1C/+24 keep the pre-grab pose (source quirk).
    wr16w(player_,0x14,uint16_t(x+dx));
    wr16w(player_,0x16,uint16_t(top+0x98));wr32w(player_,0x20,(top+0x98)*65536);
    wr16w(player_,0x56,uint16_t((q&3)<<10));
    wr16w(player_,0x116,0);player_.bytes[0x112]=0;
    wr16w(player_,0x18,uint16_t(z+dz));
    // 0x80039A38(&0x80097D9C) camera request: not ported (UNKNOWN).
    player_.bytes[0x09]=13;player_.bytes[0x0A]=0;player_.bytes[0x0B]=uint8_t(q&3);
    player_position_={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
    return true;
}

void RuntimeSession::release_ledge_8003ee68(){
    player_.bytes[0x09]=7;player_.bytes[0x0A]=4;player_.bytes[0x0B]=0;
    player_.bytes[0x75]=1;player_.bytes[0x74]=1;
    l3_pl00_shot_enable_on(&player_);l3_pl00_anim_request_80041ddc(&player_,18,0,1);
}

void RuntimeSession::refill_player_life_8005d9ec() noexcept {
    hp_=hp_max_;wr16w(player_,0x6E,hp_);actor_detection_globals_.gauge_depleted_800bbd7f=0;
}

void RuntimeSession::deliver_player_hit_target(uint32_t packet,uint32_t flags,
    const std::array<int16_t,3>& point,uint16_t word0e) noexcept {
    wr32w(player_,0x188,int32_t(packet));wr32w(player_,0x18C,int32_t(flags));
    for(size_t i=0;i<3;++i)wr16w(player_,0x190+2*i,uint16_t(point[i]));
    wr16w(player_,0x196,word0e);
}

// 0x8003C96C..0x8003CA10 of the player update: the hit handler while
// +0x110 == 0, the post-knockdown blink (+0x111, work+6 bit 1), packet clear.
void RuntimeSession::update_player_hit_8003c96c(){
    // hp_ is the HUD/reward owner; +0x6E follows it unless it is already
    // at or below zero (the death check reads a negative +0x6E).
    if(int32_t(hp_)!=std::max<int32_t>(rds16w(player_,0x6E),0))wr16w(player_,0x6E,hp_);
    if(static_cast<int8_t>(player_.bytes[0x449])==0){
        const int8_t invulnerable=static_cast<int8_t>(player_.bytes[0x110]);
        if(invulnerable==0){player_.bytes[6]|=3u;player_hit_8004174c();}
        else if(invulnerable>0){
            const uint8_t t=uint8_t(player_.bytes[0x111]-1u);player_.bytes[0x111]=t;
            if(static_cast<int8_t>(t)<0){player_.bytes[0x71]=0;player_.bytes[0x110]=0;player_.bytes[6]|=3u;}
            else if(t&2u)player_.bytes[6]&=0xFDu;
            else player_.bytes[6]|=3u;
        }else player_.bytes[6]|=3u;
    }else player_.bytes[6]|=3u;
    wr32w(player_,0x188,0);
}

// 0x8004174C. Damage applies only while the life gauge (0x800BBD78 entry,
// actor_detection.h) is shown or HP was depleted; a hit on an idle gauge only
// brings it in (PSXRecomp: 60 -> absorbed -> 50 -> 40).
void RuntimeSession::player_hit_8004174c(){
    if((source_event_work_&&source_event_work_->known[0]&&source_event_work_->active00()!=0)||source_door_event0_.active)return;
    const uint32_t packet=uint32_t(rd32w(player_,0x188));
    uint32_t damage=packet&0xFFFFFFu;
    if(damage==0&&!(packet&0x01000000u)){
        // 0x800419F0: no hit; outside actions 11/12 the stun meter decays by 4.
        const uint8_t action=player_.bytes[0x09];
        if(uint8_t(action-11u)>=2u){
            const uint8_t v=uint8_t(player_.bytes[0x73]-4u);
            player_.bytes[0x73]=static_cast<int8_t>(v)<0?0:v;
        }
        return;
    }
    if(damage){
        const int32_t armor=static_cast<int8_t>(player_.bytes[0x16C]);
        damage=uint32_t(int32_t(damage)-((int32_t(damage)*armor)>>2));
        if(damage==0)damage=1;
    }
    const int8_t direction=static_cast<int8_t>(player_.bytes[0x71]);
    if(direction<=0){
        if(direction==0){
            // Hit direction from the target point +0x190 (word +0x196 selects
            // 0x80031198 against +0x14, else ratan2 of the point + 0x800).
            const int16_t px=rds16w(player_,0x190),pz=rds16w(player_,0x194);
            std::optional<uint32_t> angle;
            if(rds16w(player_,0x196)!=0)
                angle=source_heading_80031198(px,pz,rds16w(player_,0x14),rds16w(player_,0x18),actor_angle_steps_);
            else if(actor_angle_steps_){
                const auto a=source_heading_80031198(0,0,px,pz,actor_angle_steps_);   // 0x8007BFA8(x,z)+0x800
                if(a)angle=uint32_t(*a);
            }
            const uint32_t a=angle.value_or(uint32_t(rd16w(player_,0x56)));
            const uint32_t q=((a-rd16w(player_,0x56)+rd16w(player_,0x116)+0x200u)&0xFFFu)>>10;
            player_.bytes[0x71]=uint8_t(q+1u);
        }else if((uint8_t(direction)&0x7Fu)==1u)wr16w(player_,0x116,uint16_t(rd16w(player_,0x116)+0x800u));
        const uint8_t q=player_.bytes[0x71]&0x7Fu;
        if(q==2){player_.bytes[0x112]=uint8_t((player_.bytes[0x112]+1u)&3u);wr16w(player_,0x116,uint16_t(rd16w(player_,0x116)+0x400u));}
        else if(q==4){player_.bytes[0x112]=uint8_t((player_.bytes[0x112]-1u)&3u);wr16w(player_,0x116,uint16_t(rd16w(player_,0x116)-0x400u));}
    }
    player_.bytes[0x174]=0;player_.bytes[0x177]=0;
    auto& gauge=actor_detection_globals_;
    if(packet&0x01000000u)(void)player_gauge_hit_8005d8c4(gauge,damage);
    if(packet&0x40000000u)player_gauge_deplete_8005d98c(gauge);
    int16_t hp=rds16w(player_,0x6E);
    if(player_gauge_hit_8005d8c4(gauge,0)||player_gauge_depleted_8005d938(gauge)){
        // HP (+0x6E, mirrored into hp_ for the HUD) and the stun meter.
        if(hp>0){hp=int16_t(hp-int32_t(damage));if(hp<=0){player_gauge_deplete_8005d98c(gauge);hp=0;}}
        else hp=int16_t(hp-int32_t(damage));
        wr16w(player_,0x6E,uint16_t(hp));hp_=uint16_t(hp<0?0:hp);
        player_.bytes[0x73]=uint8_t(player_.bytes[0x73]+uint8_t(damage));
        const int32_t limit=(int32_t(static_cast<int8_t>(player_.bytes[0x16A]))+1)*16;
        if(limit<static_cast<int8_t>(player_.bytes[0x73])){player_.bytes[0x09]=12;player_.bytes[0x0A]=1;}
        else player_hit_action_80041a44(packet);
    }else{
        // 0x8004197C: an idle gauge only slides in; no HP or stun change.
        if(hp>0)(void)player_gauge_hit_8005d8c4(gauge,damage);
        else player_gauge_deplete_8005d98c(gauge);
        player_hit_action_80041a44(packet);
    }
    // 0x800419B0: heading jitter -0x80 + (rand & 0x100), +0x0B from the side.
    uint32_t sample=0;
    if(tick_rng_&&tick_rng_->admitted()){
        SourceRngUpdateTransaction t;
        if(begin_source_rng_update(*tick_rng_,t,{frame_counter_,frame_counter_,SourceRngUpdatePhase::Class03Callbacks})==SourceRngStatus::Ready){
            const auto staged=stage_source_rng_class03(t,{kSourcePlayerHitRngCallerRa,kSourcePlayerWork,kSourcePlayerHitRngSlot,
                player_.bytes[8],player_.bytes[9],player_.bytes[0x0A]});
            if(staged.status==SourceRngStatus::Ready){sample=staged.sample32a;(void)commit_source_rng_update(*tick_rng_,t);}
            else rollback_source_rng_update(t);
        }
    }
    wr16w(player_,0x56,uint16_t(rd16w(player_,0x56)-0x80u+(sample&0x100u)));
    player_.bytes[0x0B]=(player_.bytes[0x71]&0x7Fu)==1u?1:0;
}

// 0x80041A44: 12 when airborne, pushed (0x41000000) or out of HP, else 11
// (unless an early action-11 phase is already running).
void RuntimeSession::player_hit_action_80041a44(uint32_t packet){
    uint8_t action=12;
    if(player_.bytes[0x74]==0&&!(packet&0x41000000u)&&rds16w(player_,0x6E)>0){
        if(player_.bytes[0x09]==11&&player_.bytes[0x0A]<2)return;
        action=11;
    }
    player_.bytes[0x09]=action;player_.bytes[0x0A]=0;
}

// Action 11, 0x8003E6B0 (flinch). 0x8001B2F0(0x16) (an Ss library call) and
// 0x800395E8 are not ported.
void RuntimeSession::update_player_hurt_8003e6b0(){
    const bool forward=player_.bytes[0x0B]!=0;
    const auto slide=[&]{
        wr16w(player_,0x44,uint16_t(rds16w(player_,0x44)+(forward?-0x40:0x40)));
        if(rds16w(player_,0x44)!=0){integrate_player_motion();return;}
        wr16w(player_,0x44,0);++player_.bytes[0x0A];
    };
    switch(player_.bytes[0x0A]){
        case 0:
            l3_pl00_anim_request_80041ddc(&player_,forward?0x21:0x20,0,1);
            wr16w(player_,0x44,uint16_t(forward?0x200:-0x200));wr16w(player_,0x46,0);wr16w(player_,0x48,0);
            player_.bytes[0x168]=1;player_.bytes[0x169]=1;
            l3_pl00_shot_enable_off(&player_);player_.bytes[0x44A]=0;
            integrate_player_motion();
            (void)enqueue_source_audio_8001a008(source_audio_queue_,0x97,0,0);
            wr16w(player_,0x108,0);++player_.bytes[0x0A];return;
        case 1:
            if(static_cast<int8_t>(player_.bytes[0xA6])==1)++player_.bytes[0x0A];
            slide();return;
        case 2:
            slide();return;
        case 3:
            if(static_cast<int8_t>(player_.bytes[0xA7])!=-1)return;
            player_.bytes[0x09]=8;player_.bytes[0x0A]=6;player_.bytes[0x71]=0;
            player_.bytes[0x168]=0;player_.bytes[0x169]=0;return;
        default:return;
    }
}

// 0x80040764 (hurt decision, phase 2): pressing jump (+0x138 in +0x11E)
// rolls to the held side, L1/Left -> +0x0B 0, R1/Right -> +0x0B 1; none or
// both picks by rand 0x8007FE50 & 1 (1 -> 0). Clears +0x168/+0x169.
bool RuntimeSession::player_side_roll_entry_80040764(){
    if((rd16w(player_,0x11E)&rd16w(player_,0x138))==0)return false;
    const uint16_t held=rd16w(player_,0x11C);
    const bool right=(held&(rd16w(player_,0x12A)|rd16w(player_,0x12E)))!=0;
    const bool left=(held&(rd16w(player_,0x128)|rd16w(player_,0x12C)))!=0;
    uint8_t side;
    if(right!=left)side=left?0:1;
    else{
        uint32_t sample=0;   // no admitted RNG profile: rand returns 0 (CANDIDATE)
        if(tick_rng_&&tick_rng_->admitted()){
            SourceRngUpdateTransaction t;
            if(begin_source_rng_update(*tick_rng_,t,{frame_counter_,frame_counter_,SourceRngUpdatePhase::Class03Callbacks})==SourceRngStatus::Ready){
                const auto staged=stage_source_rng_class03(t,{kSourcePlayerRollRngCallerRa,kSourcePlayerWork,kSourcePlayerRollRngSlot,
                    player_.bytes[8],player_.bytes[9],player_.bytes[0x0A]});
                if(staged.status==SourceRngStatus::Ready){sample=staged.sample32a;(void)commit_source_rng_update(*tick_rng_,t);}
                else rollback_source_rng_update(t);
            }
        }
        side=(sample&1u)?0:1;
    }
    player_.bytes[0x09]=9;player_.bytes[0x0A]=0;player_.bytes[0x0B]=side;
    player_.bytes[0x168]=0;player_.bytes[0x169]=0;
    return true;
}

// Action 9, 0x8003E224 (side roll; phases 0x80010BE4). +0x0B 0 rolls with
// strafe +0x200 (anim 0x19, stance 1, +0x116 = 0x400), 1 with -0x200 (0x18,
// stance 3, -0x400). It leaves through action 7 phase 5 (still airborne) or
// action 8 phase 6 (landed, the stance picks the landing).
void RuntimeSession::update_player_side_roll_8003e224(){
    const bool b=player_.bytes[0x0B]!=0;
    const bool done=static_cast<int8_t>(player_.bytes[0xA7])==-1;
    switch(player_.bytes[0x0A]){
        case 0:                                                  // 0x8003E260
            player_.bytes[0x110]=0xFF;
            if(!done)return;
            player_.bytes[0x74]=1;wr16w(player_,0x44,0);wr16w(player_,0x46,0);++player_.bytes[0x0A];
            wr16w(player_,0x48,uint16_t(b?-0x200:0x200));
            l3_pl00_anim_request_80041ddc(&player_,b?0x18:0x19,0,1);
            (void)enqueue_source_audio_8001a008(source_audio_queue_,0x92,0,0);
            return;
        case 1:                                                  // 0x8003E2E0
            if(done){
                wr16w(player_,0x44,0x200);wr16w(player_,0x46,uint16_t(int16_t(-0x80)));wr16w(player_,0x48,0);
                ++player_.bytes[0x0A];
                player_.bytes[0x112]=b?3:1;wr16w(player_,0x116,uint16_t(b?-0x400:0x400));
                l3_pl00_anim_request_80041ddc(&player_,0x1A,0,1);
            }
            player_.bytes[0x74]=1;break;
        case 2:                                                  // 0x8003E354
            wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x30));
            if(!done){player_.bytes[0x74]=1;break;}
            player_.bytes[0x110]=0;
            if(player_.bytes[0x74]!=0){l3_pl00_anim_request_80041ddc(&player_,0x1C,0,1);++player_.bytes[0x0A];}
            else{wr16w(player_,0x46,0);l3_pl00_anim_request_80041ddc(&player_,0x1B,0,1);player_.bytes[0x0A]+=2;}
            break;
        case 3:                                                  // 0x8003E3C0
            wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x30));
            if(player_.bytes[0x74]==0){
                wr16w(player_,0x46,0);l3_pl00_anim_request_80041ddc(&player_,0x1B,player_.bytes[0xA4],1);
                ++player_.bytes[0x0A];
            }else if(done){
                l3_pl00_anim_request_80041ddc(&player_,0x12,0,1);player_.bytes[0x09]=7;player_.bytes[0x0A]=5;
            }
            break;
        case 4:                                                  // 0x8003E434
            if(static_cast<int8_t>(player_.bytes[0xA6])==1){
                wr16w(player_,0x48,uint16_t(b?0xC0:-0xC0));
                (void)enqueue_source_audio_8001a008(source_audio_queue_,0x93,0,0);
                player_.bytes[0x09]=8;player_.bytes[0x0A]=6;return;
            }
            break;
        default:break;
    }
    integrate_player_motion();                                   // 0x8003E480: 0x80041E90(+44, +46, +48)
}

// Action 12, 0x8003E860 (knockdown; phases 0x80010C1C). 0x8001B2F0(0x16),
// 0x800395E8, 0x80039A38(&0x80097D9C) and 0x8005D528 are not ported.
void RuntimeSession::update_player_knockdown_8003e860(){
    const auto getup=[&](uint8_t request){
        int16_t hp=rds16w(player_,0x6E);
        if(hp<0){player_.bytes[8]=2;player_.bytes[9]=0;return;}       // death: player state 2
        l3_pl00_anim_request_80041ddc(&player_,request,0,1);
        hide_player_gauge_8005d528(actor_detection_globals_);           // 0x8003EAB0
        player_.bytes[0x112]=0;
        wr16w(player_,0x56,uint16_t(rd16w(player_,0x56)-rd16w(player_,0x116)));wr16w(player_,0x116,0);
        player_.bytes[0x09]=8;player_.bytes[0x0A]=6;player_.bytes[0x110]=1;player_.bytes[0x111]=0x30;
        player_.bytes[0x71]=0;player_.bytes[0x168]=0;player_.bytes[0x169]=0;
    };
    const auto fall=[&]{wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x30));integrate_player_motion();};
    switch(player_.bytes[0x0A]){
        case 0: case 1:
            l3_pl00_anim_request_80041ddc(&player_,0x22,player_.bytes[0x0A]!=0?6:0,1);
            wr16w(player_,0x44,uint16_t(int16_t(-0x200)));l3_pl00_shot_enable_off(&player_);
            wr16w(player_,0x46,uint16_t(int16_t(-0x160)));wr16w(player_,0x48,0);
            player_.bytes[0x74]=1;player_.bytes[0x110]=0xFF;player_.bytes[0x168]=1;player_.bytes[0x169]=1;
            player_.bytes[0x44A]=0;integrate_player_motion();
            (void)enqueue_source_audio_8001a008(source_audio_queue_,0x98,0,0);
            wr16w(player_,0x108,0);++player_.bytes[0x0A];return;
        case 2:
            if(player_.bytes[0x74]==0){
                l3_pl00_anim_request_80041ddc(&player_,0x23,0,1);
                (void)enqueue_source_audio_8001a008(source_audio_queue_,0x99,0,0);
                ++player_.bytes[0x0A];return;
            }
            if(static_cast<int8_t>(player_.bytes[0xA6])==1)player_.bytes[0x0A]=uint8_t(player_.bytes[0x0A]+2u);
            fall();return;
        case 3:
            if(static_cast<int8_t>(player_.bytes[0xA7])!=-1)return;
            getup(0x25);return;
        case 4:
            if(player_.bytes[0x74]!=0){fall();return;}
            l3_pl00_anim_request_80041ddc(&player_,0x24,0,1);
            // Landing: 0x8005D8C4(8); without armour byte +0x16A, 8 more damage.
            if(player_gauge_hit_8005d8c4(actor_detection_globals_,8)&&player_.bytes[0x16A]==0){
                const int16_t hp=int16_t(rds16w(player_,0x6E)-8);wr16w(player_,0x6E,uint16_t(hp));hp_=uint16_t(hp<0?0:hp);
            }
            {
                const auto& eye=source_gameplay_camera_.eye_800a39f0;
                const double dx=double(int16_t(eye[0]))-rds16w(player_,0x14),dy=double(int16_t(eye[1]))-rds16w(player_,0x16),
                             dz=double(int16_t(eye[2]))-rds16w(player_,0x18);
                if(const auto shake=source_camera_shake_800398f8(0x1E,0x400,0x2800,uint32_t(std::sqrt(dx*dx+dy*dy+dz*dz))))
                    source_gameplay_camera_.shake_800a395f=*shake;
            }
            (void)enqueue_source_audio_8001a008(source_audio_queue_,0x99,0,0);
            ++player_.bytes[0x0A];return;
        case 5:
            if(static_cast<int8_t>(player_.bytes[0xA7])!=-1)return;
            getup(0x29);return;
        default:return;
    }
}

void RuntimeSession::update_ledge_motion_8003eb08(){
    // USA 0x8003EB08, action 13 (ledge hang and pull-up). The table at
    // 0x80010C34 holds phases 0..6; integrate_player_motion is 0x80041E90
    // with the work's own +44/+46/+48, which each phase sets first.
    const uint16_t held=rd16w(player_,0x11C);
    const bool done=static_cast<int8_t>(player_.bytes[0xA7])==-1;
    switch(player_.bytes[0x0A]){
        case 0:
            l3_pl00_shot_enable_off(&player_);l3_pl00_anim_request_80041ddc(&player_,29,0,0);
            (void)enqueue_source_audio_8001a008(source_audio_queue_,159,0,0);
            player_.bytes[0x44A]=0;wr16w(player_,0xB4,0);player_.bytes[0x44D]=0;
            ++player_.bytes[0x0A];return;
        case 1:
            if(!done)return;
            l3_pl00_anim_request_80041ddc(&player_,30,0,0);++player_.bytes[0x0A];return;
        case 2:{
            if(held&rd16w(player_,0x126)){player_.bytes[0x0A]=6;return;}
            const RetailPlayerBounds b{};
            int32_t x=rds16w(player_,0x14),z=rds16w(player_,0x18);
            const int32_t y=rds16w(player_,0x16);
            const int32_t q=(int32_t(rds16w(player_,0x56))-rds16w(player_,0x116)+0x200)>>10;
            if(q&1)x+=(q&2)?b.x1+1:b.x0-1;
            else z+=(q&2)?b.z1+1:b.z0-1;
            const auto top=map_?ledge_point_floor(*map_,map_area_index_,player_,int16_t(x),int16_t(y-152),int16_t(z)):std::nullopt;
            if(!top){release_ledge_8003ee68();return;}
            const int32_t hang=int32_t(int16_t(uint16_t(*top+152)));
            if(std::abs(y-hang)>=32){release_ledge_8003ee68();return;}
            wr16w(player_,0x16,uint16_t(hang));wr32w(player_,0x20,hang*65536);
            player_position_.y=hang;
            if((held&rd16w(player_,0x124))==0)return;
            player_.bytes[0x75]=2;player_.bytes[0x74]=2;player_.bytes[0x76]=0;
            wr16w(player_,0x44,0);wr16w(player_,0x48,0);
            wr16w(player_,0x46,uint16_t(((rds16w(player_,0x16)-rds16w(player_,0x2E))<<5)-144));
            ++player_.bytes[0x0A];
            l3_pl00_anim_request_80041ddc(&player_,31,0,0);return;
        }
        case 3:
            integrate_player_motion();
            if(static_cast<int8_t>(player_.bytes[0xA6])==1)++player_.bytes[0x0A];
            return;
        case 4:
            wr16w(player_,0x44,80);wr16w(player_,0x46,uint16_t(int16_t(-432)));wr16w(player_,0x48,0);
            integrate_player_motion();++player_.bytes[0x0A];return;
        case 5:
            wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+48));
            integrate_player_motion();
            if(player_.bytes[0x74]==0){
                l3_pl00_anim_request_80041ddc(&player_,19,0,1);
                (void)enqueue_source_audio_8001a008(source_audio_queue_,147,0,0);
                player_.bytes[0x09]=8;player_.bytes[0x0A]=6;
            }
            if(static_cast<int8_t>(player_.bytes[0xA7])==-1)release_ledge_8003ee68();
            return;
        case 6:
            wr16w(player_,0x44,uint16_t(int16_t(-42)));wr16w(player_,0x46,0);wr16w(player_,0x48,0);
            integrate_player_motion();release_ledge_8003ee68();return;
        default:return;
    }
}

void RuntimeSession::update_running_player_motion(){
    // USA action2 0x8003CD4C. Ordinary direction0/2 and the four direction
    // initialization rows are scalar translations, not guessed acceleration.
    const auto directional_motion=[this]{
        if(l3_pl00_directional_setup_8003d124(&player_,static_cast<int8_t>(player_.bytes[0x112])))
            integrate_player_motion(false);
    };
    const bool record_current=player_animation_record_request_==player_.bytes[0xAC];
    switch(player_.bytes[0x0A]){
        case 0:{
            const uint8_t direction=player_.bytes[0x112],previous=player_.bytes[0x113];
            if(direction>3||previous>3)return;
            static constexpr uint8_t requests[4][4]={{4,5,9,7},{7,0,5,9},{9,7,0,5},{5,9,7,0}};
            static constexpr int16_t offsets[4]={0,0x400,0x800,-0x400};
            wr16w(player_,0x116,static_cast<uint16_t>(offsets[direction]));
            if(direction!=0||previous!=0)l3_pl00_shot_enable_off(&player_);
            wr16w(player_,0x44,0x200);player_.bytes[0x113]=0;
            player_.bytes[0x0A]=2;player_.bytes[0x174]|=4;
            l3_pl00_anim_request_80041ddc(&player_,requests[direction][previous],0,1);
            directional_motion();return;
        }
        case 1:
            if(record_current&&player_.bytes[0xA4]==1)++player_.bytes[0x0A];
            return;
        case 2:
            if(record_current&&static_cast<int8_t>(player_.bytes[0xA7])==-1){
                player_.bytes[0x44D]=1;player_.bytes[0x0A]=4;l3_pl00_shot_enable_on(&player_);
                l3_pl00_anim_request_80041ddc(&player_,1,player_.bytes[0x112]==1?9:0,0);
            }
            directional_motion();return;
        case 3:
            if(record_current&&player_.bytes[0xA4]==5){player_.bytes[0x44D]=1;player_.bytes[0x0A]=4;}
            [[fallthrough]];
        case 4:
            l3_pl00_turn_pair_80042044(&player_,0x28,0x28);
            directional_motion();return;
        case 5:{
            const auto direction=player_.bytes[0x112];
            if(direction>3)return;
            if(direction==0){player_.bytes[0x09]=0;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;}
            else{
                static constexpr uint8_t stop_requests[4]={0,8,10,6};
                l3_pl00_shot_enable_off(&player_);
                l3_pl00_anim_request_80041ddc(&player_,stop_requests[direction],0,0);
            }
            wr16w(player_,0x4C,0x30);++player_.bytes[0x0A];directional_motion();return;
        }
        case 6:
            if(record_current&&static_cast<int8_t>(player_.bytes[0xA6])==1){
                player_.bytes[0x09]=0;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;
                wr16w(player_,0x116,0);player_.bytes[0x112]=0;wr16w(player_,0x44,0);wr16w(player_,0xB4,0);
                l3_pl00_shot_enable_on(&player_);l3_pl00_anim_request_80041ddc(&player_,0,0,0);
            }
            return;
        default:return;
    }
}

void RuntimeSession::player_idle_motion_8003cb20(){
    if(player_.bytes[0x0A]==0){
        player_.bytes[0x0A]=1;wr16w(player_,0x44,0);wr16w(player_,0x48,0);
        player_.bytes[0x174]&=0xFC;l3_pl00_shot_enable_on(&player_);
    }else{player_.bytes[0x44D]=0;wr16w(player_,0xB4,0);}
    l3_pl00_anim_request_80041ddc(&player_,0,0,0);
}

// 0x80040AEC, the first test of the idle decision 0x8003F5D8: event byte
// 0x800C1B93 == 1 or the +0x140 look mask (R2) held enters action 14 and
// ends the decision (0x8003F5D8 then only clears +0x44A).
bool RuntimeSession::player_look_entry_80040aec(){
    const bool forced=source_event_byte_800c1b93_&&*source_event_byte_800c1b93_==1;
    if(!forced&&(rd16w(player_,0x11C)&rd16w(player_,0x140))==0)return false;
    player_.bytes[0x09]=14;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;
    player_.bytes[0x44A]=0;
    return true;
}

// Action 14 (R2 look): decision 0x80040224, then motion 0x8003EEC0.
void RuntimeSession::update_player_look_80040224_8003eec0(){
    // 0x80040224: the fire input 0x80040B68(work, 0) is driven by the platform
    // loop (context 0 for action 14). Releasing R2 (and no forced look) goes
    // back to action 0, leaves the look camera and clears the pitch; the idle
    // motion then runs the same frame (dispatch 0x8003CA70).
    const bool forced=source_event_byte_800c1b93_&&*source_event_byte_800c1b93_==1;
    if(!forced&&(rd16w(player_,0x11C)&rd16w(player_,0x140))==0){
        player_.bytes[0x09]=0;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;
        source_camera_look_exit_800394ac(source_gameplay_camera_,player_);
        wr16w(player_,0x108,0);
        player_idle_motion_8003cb20();
        return;
    }
    // 0x8003EEC0 phase 0: stop and clear the look pitch state.
    if(player_.bytes[0x0A]==0){
        player_.bytes[0x0A]=1;
        wr16w(player_,0x44,0);wr16w(player_,0x46,0);wr16w(player_,0x48,0);
        wr16w(player_,0x108,0);wr16w(player_,0x10A,0);wr16w(player_,0x10E,0);
    }
    // 0x8003EF04: with a lock-on target (word 0x80087D08) and flag bit 2 of
    // 0x80098B18 the look faces the target instead (0x8003EFB8..F160). No code
    // in the EXE or the 1.0 stage overlays dumped from the oracle stores that
    // word, so the port takes it as 0 (CANDIDATE) and runs the free look.
    // 0x80041EF4(work, 2, 0x40): up/down pitch +0x108 (Free Look option picks the mask).
    l3_pl00_axis_pair_80041ef4(&player_,2,0x40,free_look_800c1b65_);
    source_camera_look_80039630(source_gameplay_camera_,player_,rds16w(player_,0x108));
    // 0x8003EF58: turn with L1/Left vs R1/Right (0x80042094); unarmed it also
    // requests the turn/stand poses (13/0). Armed (+0x174 & 0xC0), the
    // original turns without poses unless the weapon-row byte 0x80041158
    // tests (then only +0xB4 = 0). No ported code sets +0x174 bits 0xC0 yet,
    // so that byte is not consulted: the armed turn is CANDIDATE.
    const bool armed=(player_.bytes[0x174]&0xC0u)!=0;
    const uint16_t held=rd16w(player_,0x11C);
    const uint16_t right=rd16w(player_,0x12A)|rd16w(player_,0x12E);
    const uint16_t left=rd16w(player_,0x128)|rd16w(player_,0x12C);
    const bool request=!armed;
    if(((held&right)==0)!=((held&left)==0)){
        (void)l3_pl00_turn_step_80042154(&player_,right,4,0x48);
        if(request)l3_pl00_anim_request_80041ddc(&player_,13,0,0);
    }else{
        if(request)l3_pl00_anim_request_80041ddc(&player_,0,0,0);
        wr16w(player_,0xB4,0);
    }
}

void RuntimeSession::update_ordinary_player_motion(){
    const uint16_t held=rd16w(player_,0x11C);
    const bool forward=(held&rd16w(player_,0x124))!=0,reverse=(held&rd16w(player_,0x126))!=0;
    const uint16_t side_a=rd16w(player_,0x12C),side_b=rd16w(player_,0x12E),side_pair=side_a|side_b;
    const uint16_t side_hit=held&side_pair,turn_pair=rd16w(player_,0x128)|rd16w(player_,0x12A);
    const bool modifier=(held&rd16w(player_,0x134))!=0;
    const auto idle=[this]{player_.bytes[0x09]=0;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;};
    const auto run=[this](uint8_t direction){
        const auto previous=player_.bytes[0x112];player_.bytes[0x09]=2;
        player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;player_.bytes[0x112]=direction;player_.bytes[0x113]=previous;
    };
    // These predicates cover ordinary held movement with the firing, scripted,
    // interaction and jump owners absent. Source selectors 0x80040380..40570
    // preserve their priority and simultaneous-input behavior.
    if(player_.bytes[0x09]==0&&player_look_entry_80040aec()){update_player_look_80040224_8003eec0();return;}
    if(l3_pl00_state_busy_8004324c(&player_))return;
    const auto action=player_.bytes[0x09];
    if(action!=0&&action!=1&&action!=2&&action!=4)return;
    if(action==2){
        const auto direction=player_.bytes[0x112];
        const uint16_t owner_inputs=rd16w(player_,0x144)|side_pair|rd16w(player_,0x138)|
                                    rd16w(player_,0x13A)|rd16w(player_,0x13C);
        if(direction==0){
            if(reverse){
                if(modifier){player_.bytes[0x09]=1;player_.bytes[0x0A]=0;player_.bytes[0x0B]=1;}
                else run(2);
            }else if(!forward)idle();
            else if(modifier){player_.bytes[0x09]=1;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;}
        }else if(direction==2){
            if((held&owner_inputs)==0){if(player_.bytes[0x0A]<5)player_.bytes[0x0A]=5;}
            else if(!reverse&&!modifier){
                if(forward)run(0);
                else if(side_hit!=side_pair&&(held&side_a))run(1);
                else if(side_hit!=side_pair&&(held&side_b))run(3);
                else if(player_.bytes[0x0A]<5)player_.bytes[0x0A]=5;
            }
        }else if(direction==1||direction==3){
            if((held&owner_inputs)==0||side_hit==side_pair){if(player_.bytes[0x0A]<5)player_.bytes[0x0A]=5;}
            else if(!modifier){
                if(forward)run(0);
                else if(direction==1&&reverse)run(2);
                else if(direction==1&&(held&side_b))run(3);
                else if(direction==3&&(held&side_a))run(1);
                else if(direction==3&&reverse)run(2);
                else if(!(held&(direction==1?side_a:side_b))&&player_.bytes[0x0A]<5)player_.bytes[0x0A]=5;
            }
        }
    }else{
        if(!modifier){
            if(action==4&&side_hit!=side_pair&&(held&side_a))run(1);
            else if(action==4&&side_hit!=side_pair&&(held&side_b))run(3);
            else if(forward)run(0);
            else if(side_hit!=side_pair&&(held&side_a))run(1);
            else if(side_hit!=side_pair&&(held&side_b))run(3);
            else if(reverse)run(2);
            else if(held&turn_pair){if(action!=4){player_.bytes[0x09]=4;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;}}
            else if(action!=0)idle();
        }else if(forward||reverse){
            const uint8_t backward=forward?0:1;
            if(action!=1||player_.bytes[0x0B]!=backward){player_.bytes[0x09]=1;player_.bytes[0x0A]=0;player_.bytes[0x0B]=backward;}
        }else if(held&turn_pair){if(action!=4){player_.bytes[0x09]=4;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;}}
        else if(action!=0)idle();
    }
    switch(player_.bytes[0x09]){
        case 0:player_idle_motion_8003cb20();return;
        case 1: // 0x8003CBF8: modifier-selected slow forward/reverse.
            if(player_.bytes[0x0A]==0){
                player_.bytes[0x0A]=1;wr16w(player_,0x48,0);
                wr16w(player_,0x44,static_cast<uint16_t>(player_.bytes[0x0B]?-0x50:0x50));player_.bytes[0x174]|=4;
            }
            l3_pl00_anim_request_80041ddc(&player_,player_.bytes[0x0B]?13:12,0,0);
            l3_pl00_turn_pair_80042044(&player_,player_.bytes[0x0B]?0x40:0x20,player_.bytes[0x0B]?0x40:0x20);
            integrate_player_motion(false);return;
        case 2:update_running_player_motion();return;
        case 4: // 0x8003D6DC idle-turn action, not the running turn ramp.
            if(player_.bytes[0x0A]==0){player_.bytes[0x0A]=1;wr16w(player_,0xB6,0);player_.bytes[0x44D]=0;}
            l3_pl00_anim_request_80041ddc(&player_,(held&turn_pair)==turn_pair?0:13,0,0);
            l3_pl00_turn_pair_80042044(&player_,modifier?2:4,modifier?0x20:0x48);return;
        default:return;
    }
}

void RuntimeSession::update_player_motion(){
    if(!reference_tables_) return;
    // USA 0x8003C89C saves rollback mirrors even on stationary frames.
    l3_pl00_snapshot_collision_pose(&player_);
    player_.bytes[0xAD]=player_.bytes[0xAC]; // 0x8003C918: last-request mirror.
    // 0x8003C920/C924: last-frame contact mirrors +75 = +74, +77 = +76. The
    // ledge release/pull-up write +75 directly; without this copy it stayed
    // nonzero and the walk-off fall (0x8003C4EC, +75 == 0) never started.
    player_.bytes[0x75]=player_.bytes[0x74];player_.bytes[0x77]=player_.bytes[0x76];
    player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]&0xF7u); // 0x8003C90C..C92C clears bit 8.
    const uint16_t held=rd16w(player_,0x11C);
    const uint16_t forward_mask=rd16w(player_,0x124);

    // 0x8003C96C: hit handling, then the decision/motion dispatch.
    update_player_hit_8003c96c();
    if(player_.bytes[0x09]==11){
        // Decision 0x80040140: in phase 2 the side roll 0x80040764 may take over;
        // the motion of the resulting action runs the same frame.
        if(player_.bytes[0x0A]==2)(void)player_side_roll_entry_80040764();
        if(player_.bytes[0x09]==11){update_player_hurt_8003e6b0();return;}
    }
    if(player_.bytes[0x09]==9){update_player_side_roll_8003e224();return;}   // decision 0x80040130 is empty
    if(player_.bytes[0x09]==12){update_player_knockdown_8003e860();return;}
    // Decision 0x800400B8 (actions 7/8) runs 0x80040818 first; the motion
    // handler of the action it leaves runs the same frame (0x8003CA68..CA8C).
    if(player_.bytes[0x09]==7 || player_.bytes[0x09]==8)(void)player_ledge_grab_80040818();
    if(player_.bytes[0x09]==13){
        // Decision 0x80040178: while the grab animation plays, a floor within
        // 32 of the feet drops Mega Man (action 7 phase 4, forward -42).
        if(player_.bytes[0x0A]==1 && map_){
            const auto f=runtime_player_floor_query(*map_,map_area_index_,player_);
            const int32_t floor=f.floor_y?int32_t(*f.floor_y):32767;
            if(floor-32-RetailPlayerBounds{}.y1<int32_t(rds16w(player_,0x16))){
                release_ledge_8003ee68();
                wr16w(player_,0x44,uint16_t(int16_t(-42)));wr16w(player_,0x46,0);wr16w(player_,0x48,0);
            }
        }
        if(player_.bytes[0x09]==13){update_ledge_motion_8003eb08();return;}
    }
    if(player_.bytes[0x09]==7){
        switch(player_.bytes[0x0A]){
            case 0: // 0x8003DA74 initialization; animation owns launch readiness.
                player_.bytes[0x112]=0;wr16w(player_,0x116,0);wr16w(player_,0xB4,0);
                if((held&rd16w(player_,0x148))==0)wr16w(player_,0x48,0);
                player_.bytes[0x0A]=1;l3_pl00_shot_enable_off(&player_);
                l3_pl00_anim_request_80041ddc(&player_,16,0,1);return;
            case 1:
                if(player_animation_record_request_!=player_.bytes[0xAC])return;
                if(!l3_pl00_jump_launch_8003dac0(&player_))return;
                l3_pl00_anim_request_80041ddc(&player_,17,0,1);
                update_airborne_motion();return;
            case 2:{
                update_airborne_motion();
                if(player_.bytes[0x09]!=7)return;
                const int gravity=l3_pl00_jump_hold_gravity_8003db50(&player_);
                if(gravity==0)player_.bytes[0x0A]=3;
                else if(gravity==2){l3_pl00_anim_request_80041ddc(&player_,18,0,1);player_.bytes[0x0A]=4;}
                return;
            }
            case 3:
                update_airborne_motion();
                if(player_.bytes[0x09]!=7)return;
                // Released-jump deceleration at 0x8003DBBC..DBFC.
                if(-int(rds16w(player_,0x46))>0x240)wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x240));
                else{l3_pl00_anim_request_80041ddc(&player_,18,0,1);wr16w(player_,0x46,0);player_.bytes[0x0A]=5;}
                return;
            case 4:
                l3_pl00_anim_request_80041ddc(&player_,18,0,1);player_.bytes[0x0A]=5;
                [[fallthrough]];
            case 5:
                update_airborne_motion();
                if(player_.bytes[0x09]==7)wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x30));
                return;
            default:return;
        }
    }
    if(player_.bytes[0x09]==8){
        // USA 0x8003DC5C, direction-0 running-jump owner. Other directional
        // air-control rows and the modifier landing owner remain unproved.
        if(player_.bytes[0x112]==0){
            switch(player_.bytes[0x0A]){
                case 0:
                    player_.bytes[0x74]=1;player_.bytes[0x44D]=1;
                    player_.bytes[0x0A]=2;player_.bytes[0xAD]=player_.bytes[0xAC];
                    wr16w(player_,0x46,uint16_t(int16_t((player_.bytes[0x16B]&1)?-0x320:-0x1C0)));
                    if((held&rd16w(player_,0x148))==0)wr16w(player_,0x48,0);
                    l3_pl00_shot_enable_on(&player_);
                    l3_pl00_anim_request_80041ddc(&player_,20,0,1);
                    update_airborne_motion();return;
                case 1:
                case 2:
                    update_airborne_motion();
                    if((held&rd16w(player_,0x138))==0)++player_.bytes[0x0A];
                    else{
                        const int16_t next=int16_t(uint16_t(rds16w(player_,0x46)+0x30));
                        wr16w(player_,0x46,uint16_t(next));
                        if(next>=0){
                            l3_pl00_anim_request_80041ddc(&player_,21,0,1);
                            player_.bytes[0x0A]=uint8_t(player_.bytes[0x0A]+3);
                        }
                    }
                    return;
                case 3:
                    update_airborne_motion();
                    if(-int(rds16w(player_,0x46))>0x240)
                        wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x240));
                    else{
                        l3_pl00_anim_request_80041ddc(&player_,21,0,1);
                        wr16w(player_,0x46,0);player_.bytes[0x0A]=uint8_t(player_.bytes[0x0A]+2);
                    }
                    return;
                case 4:
                    l3_pl00_anim_request_80041ddc(&player_,18,0,1);
                    wr16w(player_,0x44,0x200);++player_.bytes[0x0A];
                    [[fallthrough]];
                case 5:
                    update_airborne_motion();
                    wr16w(player_,0x46,uint16_t(rds16w(player_,0x46)+0x30));return;
                default:break;
            }
        }
        // Landing 0x8003DE40 (phase 6), by stance +0x112: forward/side/back
        // held runs on (action 2 phase 2, anim 0x17), otherwise the stance's
        // landing pose (0x2A/0x2B/0x2D/0x2C) and phase 7. Holding the +0x134
        // button lands too, except stance 0 with +0x44A >= 0x11, which starts
        // action 3 (0x8003DEE0, anim 0x3B): action 3 is not ported, so that
        // case holds here. The animation gate is the port's request mirror.
        if(player_animation_record_request_!=player_.bytes[0xAC])return;
        if(player_.bytes[0x0A]==6 && static_cast<int8_t>(player_.bytes[0xA7])==-1){
            const uint8_t stance=player_.bytes[0x112];
            const bool charge=(held&rd16w(player_,0x134))!=0;
            if(stance==0&&charge&&player_.bytes[0x44A]>=0x11)return;
            l3_pl00_shot_enable_off(&player_);                  // 0x800423A0
            const auto run_on=[&]{
                wr16w(player_,0x44,0x200);wr16w(player_,0x46,0);
                player_.bytes[0x09]=2;player_.bytes[0x0A]=2;player_.bytes[0x0B]=0;
                l3_pl00_anim_request_80041ddc(&player_,0x17,0,0);
            };
            const auto land=[&](uint8_t pose){l3_pl00_anim_request_80041ddc(&player_,pose,0,0);++player_.bytes[0x0A];};
            switch(stance){
                case 0:if(!charge&&(held&forward_mask))run_on();else land(0x2A);break;
                case 1:if(!charge&&(held&rd16w(player_,0x12C)))run_on();else land(0x2B);break;
                case 2:if(!charge&&(held&rd16w(player_,0x126)))run_on();else land(0x2D);break;
                case 3:if(!charge&&(held&rd16w(player_,0x12E)))run_on();else land(0x2C);break;
                default:run_on();break;
            }
        }else if(player_.bytes[0x0A]==7 && static_cast<int8_t>(player_.bytes[0xA7])==-1){
            player_.bytes[0x09]=0;player_.bytes[0x0A]=0;
            wr16w(player_,0x44,0);wr16w(player_,0x48,0);wr16w(player_,0xB4,0);
            wr16w(player_,0x116,0);player_.bytes[0x112]=0;player_.bytes[0x44A]=0;
            l3_pl00_shot_enable_on(&player_);l3_pl00_anim_request_80041ddc(&player_,0,0,0);
        }
        return;
    }

    if(player_.bytes[0x09]==14){update_player_look_80040224_8003eec0();return;}
    update_ordinary_player_motion();
}

void RuntimeSession::update_player_contact(){
    // Keep unsupported geometry a hold: preparing the earlier adhesion owner
    // must not publish only half of a frame whose later response is unknown.
    static constexpr std::array<size_t,16> adhesion_offsets{{
        0x09,0x0A,0x0B,0x16,0x17,0x20,0x21,0x22,0x23,
        0x46,0x47,0x74,0x168,0x169,0x110,0x111}};
    std::array<uint8_t,adhesion_offsets.size()> before_adhesion{};
    for(size_t i=0;i<adhesion_offsets.size();++i)before_adhesion[i]=player_.bytes[adhesion_offsets[i]];
    const auto requested_position=player_position_;
    // Original 0x8003C610..C6F8 queries/adheres to the floor before calling
    // 0x8004B414 at C6FC. Adhesion can introduce a wall/ceiling overlap: the
    // same frame's geometry solver must see that resulting requested pose.
    player_contact_=runtime_player_floor_query(*map_,map_area_index_,player_);
    // Floor adhesion/fall at 0x8003C4EC..0x8003C6F8 (decompiled 8003C4EC):
    //   if (work+8 in {1,2} && work+74 == 0 && work+76 == 0) {
    //     floor = 80048E6C(work) - bounds+10;
    //     if (y < floor-0x20) { if (work+75 == 0) {fall action 7/4 ...} work+74 = 1; }
    //     else if (y < floor) { y = floor; }
    //   }
    // The no-floor query returns 32767, so leaving the floor (or the grid)
    // selects the fall branch. 0.0.15.0 removes the earlier native-only
    // "already grounded" precondition, which let Mega Man walk on air.
    // Unported: work+9==3 stops cues 0x8E/0x8F.
    const uint8_t work08=player_.bytes[0x08];
    if(work08>=1&&work08<=2&&player_.bytes[0x74]==0&&player_.bytes[0x76]==0){
        const int32_t floor=player_contact_.floor_y?int32_t(*player_contact_.floor_y):32767;
        if(player_position_.y<floor-32){
            if(player_.bytes[0x75]==0){
                // 0x8003C650: walking off an edge in the R2 look leaves the
                // look camera first and clears the pitch.
                if(player_.bytes[0x09]==14){
                    source_camera_look_exit_800394ac(source_gameplay_camera_,player_);
                    wr16w(player_,0x108,0);
                }
                player_.bytes[0x09]=7;player_.bytes[0x0A]=4;player_.bytes[0x0B]=0;
                wr16w(player_,0x46,0);player_.bytes[0x168]=0;player_.bytes[0x169]=0;
                player_.bytes[0x110]=1;player_.bytes[0x111]=0;
            }
            player_.bytes[0x74]=1;
            player_contact_.grounded=false;
        }else if(player_position_.y<floor){
            wr16w(player_,0x16,static_cast<uint16_t>(floor));
            wr32w(player_,0x20,floor*65536);sync_primary_position_from_fixed();
            player_contact_.scratch.y=static_cast<int16_t>(floor);player_contact_.grounded=true;
        }
    }
    player_contact_=runtime_player_contact_step(*map_,map_area_index_,player_);
    if(player_contact_.status==RuntimeContactStatus::Unsupported){
        // A primitive response that is not yet translated (remaining diagonal
        // subtypes and slope/step codes via 0x8004BDC8) must not become
        // free motion: through 0.0.14.51 the requested pose was accepted and
        // Mega Man walked through walls and off the map. Apply the original
        // 0x8004B414 failure contract instead (negative result: restore the
        // +2C/+34 pre-move pose), exactly like IterationLimit. CANDIDATE policy
        // until those responses are ported; never a new collision rule.
        for(size_t i=0;i<adhesion_offsets.size();++i)player_.bytes[adhesion_offsets[i]]=before_adhesion[i];
        player_position_=requested_position;
        player_contact_.scratch={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18),player_.bytes[0x74]};
        l3_pl00_apply_contact_result_8004b414(&player_,static_cast<int32_t>(0x80000000u),&player_contact_.scratch);
        sync_primary_position_from_fixed();
        return;
    }
    if(player_contact_.result!=0){
        // The bounded solver's explicit negative result is the original
        // failure contract. Do not turn an iteration failure into free motion
        // by returning before the source rollback wrapper has consumed it.
        l3_pl00_apply_contact_result_8004b414(&player_,player_contact_.result,&player_contact_.scratch);
        sync_primary_position_from_fixed();
    }
    if(player_contact_.status==RuntimeContactStatus::IterationLimit)return;
    if(player_.bytes[0x74]==1)player_contact_.grounded=false;
    const uint16_t pressed=rd16w(player_,0x11E);
    if(player_contact_.grounded.value_or(false)&&(pressed&rd16w(player_,0x138))!=0){
        const auto action=player_.bytes[0x09];
        if(action<=1 || action==4){
            // 0x800406A8 selects action7; 0x800406DC selects running action8.
            player_.bytes[0x09]=7;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;
        }else if(action==2 && player_.bytes[0x112]==0){
            player_.bytes[0x09]=8;player_.bytes[0x0A]=0;player_.bytes[0x0B]=0;
        }
    }
}

std::optional<size_t> RuntimeSession::nearest_target_index()const{
    std::optional<size_t> best; int64_t bestd=std::numeric_limits<int64_t>::max(); const int64_t maxd=int64_t(combat_tuning_.lock_range)*combat_tuning_.lock_range;
    for(size_t i=0;i<targets_.size();++i){const auto&t=targets_[i];if(!t.active||!t.targetable||t.hp<=0)continue;const auto d=dist2_xz(player_position_,t.position);if(d<maxd&&d<bestd){best=i;bestd=d;}}
    return best;
}

void RuntimeSession::update_lock_on(const RuntimeInputFrame& in){
    const bool toggle=settings_.lock_on_mode==L3_LOCK_ON_TOGGLE;
    if(toggle){if(in.lock_pressed){if(locked_target_index_)locked_target_index_.reset();else locked_target_index_=nearest_target_index();}}
    else {locked_target_index_=in.lock_held?nearest_target_index():std::optional<size_t>{};}
    if(locked_target_index_){const size_t i=*locked_target_index_;if(i>=targets_.size()||!targets_[i].active||!targets_[i].targetable||targets_[i].hp<=0||dist2_xz(player_position_,targets_[i].position)>=int64_t(combat_tuning_.lock_range)*combat_tuning_.lock_range)locked_target_index_.reset();}
}

void RuntimeSession::spawn_buster_projectile(){
    if(!l3_pl00_shot_is_enabled(&player_)||l3_pl00_state_busy_8004324c(&player_))return;
    size_t active=0;for(const auto&p:projectiles_)if(p.active)++active;if(active>=combat_tuning_.max_projectiles)return;
    RuntimeProjectile p; p.serial=next_projectile_serial_++;p.position=player_position_;p.position.y+=0x20;p.lifetime=combat_tuning_.projectile_lifetime;p.radius=combat_tuning_.projectile_radius;p.damage=combat_tuning_.projectile_damage;
    RuntimeVec3i target{};bool has=false;if(locked_target_index_&&*locked_target_index_<targets_.size()){target=targets_[*locked_target_index_].position;has=true;}
    if(has){double dx=double(target.x-p.position.x),dy=double(target.y-p.position.y),dz=double(target.z-p.position.z);double len=std::sqrt(dx*dx+dy*dy+dz*dz);if(len<1.0)len=1.0;p.velocity={int32_t(std::lround(dx/len*combat_tuning_.projectile_speed)),int32_t(std::lround(dy/len*combat_tuning_.projectile_speed)),int32_t(std::lround(dz/len*combat_tuning_.projectile_speed))};}
    else if(reference_tables_){const auto&t=reference_tables_->trig[player_yaw()&0x0FFFu];p.velocity={int32_t((-int64_t(t.sin_q12)*combat_tuning_.projectile_speed)/4096),0,int32_t((-int64_t(t.cos_q12)*combat_tuning_.projectile_speed)/4096)};}
    else{const double ang=(double(player_yaw())/4096.0)*6.2831853071795864769;p.velocity={int32_t(std::lround(-std::sin(ang)*combat_tuning_.projectile_speed)),0,int32_t(std::lround(-std::cos(ang)*combat_tuning_.projectile_speed))};}
    projectiles_.push_back(p);
}

void RuntimeSession::update_projectiles(){
    for(auto&p:projectiles_){if(!p.active)continue;p.position.x+=p.velocity.x;p.position.y+=p.velocity.y;p.position.z+=p.velocity.z;if(++p.age>=p.lifetime){p.active=false;continue;}for(auto&t:targets_){if(!t.active||t.hp<=0)continue;const int64_t rr=int64_t(p.radius+t.radius)*(p.radius+t.radius);if(dist2(p.position,t.position)<=rr){t.hp-=p.damage;if(t.hp<=0){t.hp=0;t.active=false;if(locked_target_index_&&*locked_target_index_==size_t(&t-targets_.data()))locked_target_index_.reset();}p.active=false;break;}}}
    projectiles_.erase(std::remove_if(projectiles_.begin(),projectiles_.end(),[](const auto&p){return !p.active;}),projectiles_.end());
}

SourceSaveBlockInputs RuntimeSession::source_save_block_inputs(uint8_t slot) const {
    SourceSaveBlockInputs in; in.slot=slot; in.player=player_;
    wr16w(in.player,0x6E,hp_);wr16w(in.player,0xB0,hp_max_);   // 0x800B521E / 0x800B5260 (0x8005DA78)
    auto w32=[&](size_t o,uint32_t v){for(int i=0;i<4;++i)in.globals_800c1b10[o+size_t(i)]=uint8_t(v>>(8*i));};
    w32(0x0C,frame_counter_); w32(0x1C,uint32_t(source_money_800c1b2c_));
    in.globals_800c1b10[0x50]=uint8_t(stage_);in.globals_800c1b10[0x51]=uint8_t(map_area_index_);
    in.globals_800c1b10[0x54]=turn_setting_800c1b64_;
    // The block holds 0x800BE378 as the original lays it out (0x8001DA58: bit 0x80 >> (n & 7)).
    for(size_t i=0;i<std::min<size_t>(story_flags_.size(),in.flags_800be378.size());++i)
        in.flags_800be378[i]=source_flag_byte_layout_swap(story_flags_[i]);
    uint32_t r=frame_counter_*1103515245u+12345u;
    for(auto& sd:in.seeds){const uint32_t hi=(r>>16)&0x7fffu;r=r*1103515245u+12345u;sd=(hi<<16)|((r>>16)&0x7fffu);r=r*1103515245u+12345u;}
    return in;
}
void RuntimeSession::start_dialogue(MessageRef ref){
    if(!message_banks_ || ref.bank>=message_banks_->size()||ref.block>=(*message_banks_)[ref.bank].blocks.size())throw std::out_of_range("dialogue reference out of range");
    dialogue_={};dialogue_.active=true;dialogue_.ref=ref;dialogue_cursor_.emplace((*message_banks_)[ref.bank]);dialogue_cursor_->start_block(ref.block);history_.push(ref);
}
void RuntimeSession::start_source_tutorial_dialogue(MessageRef ref){
    start_dialogue(ref);dialogue_.source_controls_inline=true;dialogue_.gates_gameplay=false;
}

void RuntimeSession::bind_tutorial_triggers(std::shared_ptr<const TutorialTriggerCatalog> catalog){
    tutorial_catalog_=std::move(catalog);reset_tutorial_triggers();
}
void RuntimeSession::reset_e007_objects(){
    // One object per static E0/07 record, initialized on area load.
    e007_objects_.clear();
    if(!map_)return;
    for(const auto& instance:area_.stage.instances){
        const auto& o=instance.object;
        if(o.source_class!=0xE0||o.subtype!=7)continue;
        if(auto obj=source_e007_init_80115a88(*map_,map_area_index_,o.source_position,o.source_param3,story_flag(0x607)))
            e007_objects_.push_back(*obj);
    }
}
// E0 objects call 0x8001A050(id, this + 0x38): the pointed words are +0x38
// (x | y << 16) and +0x3C (z).
void RuntimeSession::queue_object_sound(uint16_t id,const std::array<int16_t,3>& p){
    if(id)(void)enqueue_source_audio_8001a050(source_audio_queue_,id,
        {{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}});
}
void RuntimeSession::update_e007_objects(){
    const std::array<int16_t,3> p{{int16_t(player_position_.x),int16_t(player_position_.y),int16_t(player_position_.z)}};
    for(auto& o:e007_objects_){
        const auto step=source_e007_step(o,story_flag(0x607),story_flag(0x61F),p);
        if(step.set_607)set_story_flag(0x607,true);
        if(step.set_60a)set_story_flag(0x60A,true);
        if(step.descriptor_write)write_idx_descriptor(o.idx_cell,*step.descriptor_write);
        queue_object_sound(step.sound,o.position);
        // 0x800398E0: a positive argument replaces the camera shake byte.
        // 0x8001B2F0(0xF) -> 0x80071220 (an Ss library call, UNKNOWN) is not ported.
        if(step.shake_frames>0)source_gameplay_camera_.shake_800a395f=step.shake_frames;
    }
}
void RuntimeSession::reset_e008_objects(){
    e008_objects_.clear();e008_slots_.clear();e008_proxy_requests_.clear();
    e008_hit_targets_={};player_check_target_.reset();player_check_distance_=0;
    for(size_t i=0;i<e008_hit_targets_.size();++i)e008_hit_targets_[i].source_address=0x80122620u+uint32_t(i)*16u;
    if(!map_)return;
    uint8_t slot=0;
    for(const auto& instance:area_.stage.instances){
        const auto& o=instance.object;
        if(o.source_class==0xE0)++slot;
        if(o.source_class!=0xE0||o.subtype!=8)continue;
        if(auto obj=source_e008_init_80115eac(*map_,map_area_index_,o.source_position,o.source_param3,
                                              story_flag(0x608),story_flag(0x609))){
            e008_objects_.push_back(*obj);e008_slots_.push_back(uint8_t(slot-1));
        }
    }
}
void RuntimeSession::update_e008_objects(SourceRngService* rng){
    e008_proxy_requests_.clear();
    SourceRngUpdateTransaction rng_t;bool rng_begun=false,rng_used=false;
    for(size_t i=0;i<e008_objects_.size();++i){
        auto& o=e008_objects_[i];
        auto& target=e008_hit_targets_[o.record()];
        SourceE008HitRecord record{target.packet_00,target.point_08,target.word_0e};
        SourceE008Inputs in;
        in.flag_608=story_flag(0x608);in.flag_609=story_flag(0x609);in.flag_61d=story_flag(0x61D);
        in.checked_by_player=player_check_target_==i;
        // Target state 1 draws rand() (RA 0x80116244) only when the blink
        // counter +9 runs out without damage. CANDIDATE: the door pulse draws
        // (0x80116870/0x80116934/0x80116988) are not on the stream yet.
        if(o.target&&o.state==1&&!(record.packet&0xFFFFFFu)&&o.blink_09==1&&rng&&rng->admitted()){
            if(!rng_begun&&begin_source_rng_update(*rng,rng_t,{frame_counter_,frame_counter_,SourceRngUpdatePhase::E0ObjectCallback})==SourceRngStatus::Ready)
                rng_begun=true;
            if(rng_begun&&i<e008_slots_.size()){
                const auto staged=stage_source_rng_e0(rng_t,{kSourceE008BlinkRngCallerRa,0x800bf118u+uint32_t(e008_slots_[i])*0x50u,e008_slots_[i]});
                if(staged.status==SourceRngStatus::Ready){in.random_sample=staged.sample32a;rng_used=true;}
            }
        }
        const auto step=source_e008_step(o,record,in);
        target.packet_00=record.packet;
        if(step.set_608)set_story_flag(0x608,true);
        if(step.set_609)set_story_flag(0x609,true);
        if(step.set_60e)set_story_flag(0x60E,true);
        if(step.clear_player_check&&player_check_target_==i)player_check_target_.reset();
        if(step.descriptor_write&&o.idx_cell)write_idx_descriptor(*o.idx_cell,*step.descriptor_write);
        if(step.register_proxy)e008_proxy_requests_.push_back({step.proxy_point,o.record(),e008_slots_[i]});
        queue_object_sound(step.sound,o.position);
        if((step.debris_effects||step.burst_effect)&&reference_tables_){
            const int32_t sn=reference_rsin_8007a060(*reference_tables_,o.heading_30);
            const int32_t cs=reference_rcos_8007a12c(*reference_tables_,o.heading_30);
            const auto& q=o.position;
            // 0x801165A4: three 1/0x83/2 puffs 0x40 apart along the heading, y - 0x10.
            for(int32_t k=0;k<step.debris_effects;++k)
                e0_effects_.push_back({1,0x83,2,0x1c,3,{{int16_t(q[0]-int16_t((sn*0x40*k)>>12)),int16_t(q[1]-0x10),
                    int16_t(q[2]-int16_t((cs*0x40*k)>>12)),0}},0x801165a4u});
            // 0x8011669C: one 5/0x80/0x82 burst 100 units back along the heading.
            if(step.burst_effect)
                e0_effects_.push_back({5,0x80,0x82,0x38,3,{{int16_t(q[0]-int16_t((sn*100)>>12)),q[1],
                    int16_t(q[2]-int16_t((cs*100)>>12)),0}},0x8011669cu});
        }
    }
    if(rng_begun){if(rng_used)(void)commit_source_rng_update(*rng,rng_t);else rollback_source_rng_update(rng_t);}
}
void RuntimeSession::update_e005_objects(SourceRngService* rng){
    e005_proxy_requests_.clear();
    if(e005_revision_!=conditional_spawn_revision_){
        // A new conditional group allocates fresh objects (state 0 0x80113F2C).
        e005_revision_=conditional_spawn_revision_;e005_boxes_.clear();
        uint8_t static_e0=0;
        for(const auto& instance:area_.stage.instances)if(instance.object.source_class==0xE0)++static_e0;
        uint8_t e0_order=0;
        for(size_t i=0;i<conditional_spawn_objects_.records.size();++i){
            const auto& r=conditional_spawn_objects_.records[i];
            if(r.object_class!=0xE0)continue;
            const uint8_t slot=uint8_t(static_e0+e0_order++);   // CANDIDATE pool order
            if(uint8_t(r.words_02_to_0a[0]&0xFFu)!=5||slot>=32)continue;
            E005Box box;box.conditional_index=i;box.slot=slot;
            box.object=source_e005_init_80113f2c({{r.x,r.y,r.z}},uint8_t(r.words_02_to_0a[0]>>8),r.tail_12);
            box.target.source_address=0x800bf118u+uint32_t(slot)*0x50u+0x30u;
            e005_boxes_.push_back(box);
        }
    }
    if(e005_boxes_.empty())return;
    SourceRngUpdateTransaction rng_t;bool rng_begun=false;
    if(rng&&rng->admitted()&&begin_source_rng_update(*rng,rng_t,{frame_counter_,frame_counter_,SourceRngUpdatePhase::E0ObjectCallback})==SourceRngStatus::Ready)
        rng_begun=true;
    bool rng_used=false;
    for(size_t b=0;b<e005_boxes_.size();++b){
        auto& box=e005_boxes_[b];
        if(box.object.released)continue;
        std::optional<uint16_t> sample;
        if(rng_begun){
            const auto staged=stage_source_rng_e0(rng_t,{kSourceE005RngCallerRa,0x800bf118u+uint32_t(box.slot)*0x50u,box.slot});
            box.rng_status=uint8_t(staged.status);
            if(staged.status==SourceRngStatus::Ready){sample=staged.sample32a;rng_used=true;}
        } else box.rng_status=0xFE;
        const auto step=source_e005_step(box.object,box.target.packet_00,sample);
        queue_object_sound(step.sound,box.object.position);
        if(step.set_flag&&*step.set_flag<kL3StoryFlagBytes*8u)set_story_flag(*step.set_flag,true);
        if(step.break_effect){
            const auto& q=box.object.position;
            e0_effects_.push_back({5,0x80,0x42,0x38,3,{{q[0],int16_t(q[1]-0x80),q[2],0}},0x801141ecu});
        }
        if(step.reward_record)
            e005_rewards_.push_back({{{box.object.position[0],box.object.position[1],box.object.position[2],0}},*step.reward_record});
        if(step.reward_needs_random)box.reward_without_random=true;
        if(step.released)note_conditional_object_released(box.conditional_index);
        if(step.register_proxy)e005_proxy_requests_.push_back({step.proxy_point,step.proxy_mode,step.proxy_word_18,b});
    }
    if(rng_begun){if(rng_used)(void)commit_source_rng_update(*rng,rng_t);else rollback_source_rng_update(rng_t);}
}
void RuntimeSession::update_action_check_800411dc(){
    // Gates: 0x8003A13C (byte 0x800A3962 negative; its owner is untraced, so
    // gameplay-owned follow play stands in, CANDIDATE), +0x174 & 0xC0, +0x177.
    if((player_.bytes[0x174]&0xC0u)||player_.bytes[0x177])return;
    if(!reference_tables_)return;
    const uint16_t held=rd16w(player_,0x11C),action=rd16w(player_,0x136);
    if(!(held&action)||player_.bytes[0x74]){player_check_target_.reset();player_check_npc_.reset();return;}
    std::vector<SourceActionCheckCandidate> candidates;std::vector<size_t> owner;
    for(size_t i=0;i<e008_objects_.size();++i){
        const auto& o=e008_objects_[i];
        if(o.released||!o.check_box)continue;
        candidates.push_back({o.position,*o.check_box});owner.push_back(i);
    }
    // Shared NPC talk: objects that registered with 0x80051B68 kind 1 on
    // their last update (ST03's generic NPCs), with their +0x10 check box.
    // CANDIDATE: only kind 1 is a candidate.
    const size_t e008_count=owner.size();
    for(size_t i=0;i<st03_objects_.size();++i){
        if(!st03_objects_[i].w.live||!st03_object_ticks_[i].checkable)continue;
        const auto& b=st03_objects_[i].check_box;
        candidates.push_back({st03_objects_[i].w.raw_14,SourceE008Box{b[0],b[1],b[2],b[3],b[4],b[5]}});owner.push_back(i);
    }
    const uint16_t heading=uint16_t(player_.bytes[0x56]|(uint16_t(player_.bytes[0x57])<<8))&0xFFFu;
    const auto r=source_action_check_800411dc(*reference_tables_,
        {{int16_t(player_position_.x),int16_t(player_position_.y),int16_t(player_position_.z)}},heading,candidates);
    player_check_npc_.reset();
    if(r.index&&*r.index>=e008_count){player_check_target_.reset();player_check_npc_=owner[*r.index];player_check_distance_=r.distance_182;}
    else if(r.index){player_check_target_=owner[*r.index];player_check_distance_=r.distance_182;}
    else player_check_target_.reset();
}
void RuntimeSession::reset_tutorial_triggers(){
    reset_e007_objects();reset_e008_objects();
    // A new E0/06 object (area load) restarts at state 0 (0x80114460).
    tutorial_triggers_.bind(tutorial_catalog_.get());tutorial_triggers_active_=false;
    tutorial_trigger_tick_={};tutorial_pause_mode_=0;
    if(!tutorial_catalog_)return;
    for(const auto& instance:area_.stage.instances){
        const auto& o=instance.object;
        if(o.source_class==0xE0&&o.subtype==6){tutorial_triggers_active_=true;break;}
    }
}
namespace {
class SessionTutorialHost final:public TutorialTriggerHost{
public:
    SessionTutorialHost(RuntimeSession& s,L3PlayerCompatWork& player,uint16_t bank,
        uint32_t& pause_mode,std::vector<uint32_t>& voices)
        :s_(s),player_(player),bank_(bank),pause_(pause_mode),voices_(voices){}
    bool flag(uint16_t id) const override{return s_.story_flag(id);}
    void set_flag(uint16_t id) override{s_.set_story_flag(id,true);}
    void clear_flag(uint16_t id) override{s_.set_story_flag(id,false);}
    void request_message(int8_t block) override{
        // 0x8005382C refuses while a slot-0 message runs; the bank is the area's.
        if(block<0)return;
        try{s_.start_source_tutorial_dialogue({bank_,uint16_t(block)});}catch(const std::out_of_range&){}
    }
    bool message_active() const override{return s_.dialogue().active;}
    void voice(uint32_t clip) override{voices_.push_back(clip);}
    void pause_objects(uint16_t,uint32_t mode) override{pause_=mode;}
    uint8_t& player_bd() override{return player_.bytes[0xBD];}
private:
    RuntimeSession& s_;L3PlayerCompatWork& player_;uint16_t bank_;uint32_t& pause_;std::vector<uint32_t>& voices_;
};
}
void RuntimeSession::update_tutorial_triggers(){
    if(!tutorial_triggers_active_)return;
    TutorialTriggerWorld world;
    world.area=area_index_;
    world.player_x=int16_t(player_position_.x);world.player_y=int16_t(player_position_.y);world.player_z=int16_t(player_position_.z);
    world.player_heading=uint16_t(player_.bytes[0x56]|(uint16_t(player_.bytes[0x57])<<8));
    if(player_contact_.floor_y)world.player_floor_y=*player_contact_.floor_y;
    world.class20_xz=tutorial_class20_xz_;
    // CANDIDATE: area N uses message bank st00_0N (banks are loaded in that order).
    SessionTutorialHost host(*this,player_,uint16_t(area_index_>0?area_index_-1:0),tutorial_pause_mode_,tutorial_voice_requests_);
    tutorial_trigger_tick_=tutorial_triggers_.tick(host,world);
}

void RuntimeSession::stop_dialogue(){dialogue_.waiting_for_choice=false;dialogue_.closing=false;dialogue_.call_stack.clear();dialogue_.active=false;dialogue_.waiting_for_advance=false;dialogue_.waiting_for_script=false;dialogue_.waiting_for_audio=false;dialogue_.waiting_audio_id=0;dialogue_.wait_frames=0;dialogue_cursor_.reset();}

void RuntimeSession::update_dialogue(const RuntimeInputFrame& in){
    if(!dialogue_.active||!dialogue_cursor_)return;
    if(dialogue_.waiting_for_audio)return;
    if(dialogue_.wait_frames){--dialogue_.wait_frames;if(!dialogue_.wait_frames&&dialogue_.closing)stop_dialogue();return;}
    if(dialogue_.waiting_for_choice){
        const uint8_t count=uint8_t(dialogue_.choice_targets.size());
        if(in.dialogue_left&&dialogue_.choice>0)--dialogue_.choice;
        if(in.dialogue_right&&dialogue_.choice+1<count)++dialogue_.choice;
        if(!in.advance_dialogue)return;
        dialogue_.waiting_for_choice=false;
        const uint8_t target=dialogue_.choice<count?dialogue_.choice_targets[dialogue_.choice]:0xFF;
        dialogue_.choice_targets.clear();dialogue_.option_glyph_at.clear();dialogue_.choice=0;
        dialogue_.visible_glyphs.clear();
        // 0xFF continues after MULTI; another value restarts that block.
        if(target!=0xFF){
            if(target>=(*message_banks_)[dialogue_.ref.bank].blocks.size()){stop_dialogue();return;}
            dialogue_.ref.block=target;dialogue_cursor_->start_block(target);
        }
    }
    if(dialogue_.waiting_for_advance){if(!in.advance_dialogue)return;dialogue_.waiting_for_advance=false;}
    if(dialogue_.waiting_for_script)return;
    if(dialogue_.pending_step_op){
        // 0xB2 life +2 per update to the maximum (0x8005DA78); 0xB3 special weapon (0x8005DAEC) and
        // 0xB4 shield (0x8005DA1C) have nothing to do in the port yet (CANDIDATE: done at once).
        if(dialogue_.pending_step_op==0xB2){
            if(uint32_t(hp_)+2u<hp_max_){hp_=uint16_t(hp_+2);wr16w(player_,0x6E,hp_);return;}
            hp_=hp_max_;wr16w(player_,0x6E,hp_);
        }
        dialogue_.pending_step_op=0;
    }
    unsigned budget=settings_.text_speed==L3_TEXT_SPEED_INSTANT?64u:(settings_.text_speed==L3_TEXT_SPEED_FAST?4u:1u);
    MmlRuntimeEvent ev;
    while(budget--&&dialogue_cursor_->next(ev)){
        switch(ev.kind){
            case MmlRuntimeEventKind::Glyph:
                dialogue_.visible_glyphs.push_back(ev.opcode);
                // 0x80053D74: 0x8001A008(0x84, 0, 100) for each glyph (CANDIDATE: the
                // 0x40000000 bit is not modelled; the bits start clear).
                if(dialogue_.source_controls_inline&&!dialogue_.no_char_sfx_20000000&&!dialogue_.voiced_40000)
                    (void)enqueue_source_audio_8001a008(source_audio_queue_,0x84,0,100);
                break;
            case MmlRuntimeEventKind::Newline: dialogue_.visible_glyphs.push_back(0x86); break;
            case MmlRuntimeEventKind::Audio:{const uint32_t id=args_u32le(ev.args);dialogue_.audio_requests.push_back({dialogue_.ref,ev.args,id});
                dialogue_.voiced_40000=true;
                // Tutorial messages: the original continues once the drive reports
                // the clip started (0x800548C4 / 0x8001D878); the frontend plays it.
                if(dialogue_.source_controls_inline)break;
                dialogue_.waiting_for_audio=true;dialogue_.waiting_audio_id=id;return;}
            case MmlRuntimeEventKind::Wait: dialogue_.wait_frames=ev.args.size()>=2?uint16_t(ev.args[0]|(uint16_t(ev.args[1])<<8)):0;if(dialogue_.wait_frames)return;break;
            case MmlRuntimeEventKind::Next: dialogue_.waiting_for_advance=true; return;
            case MmlRuntimeEventKind::Selection:
            case MmlRuntimeEventKind::Multi:
            case MmlRuntimeEventKind::Control:
            case MmlRuntimeEventKind::UnknownControl:
                if(dialogue_.source_controls_inline){
                    if(ev.opcode==0x84){ // CLOSE: hold the window for its u16 frames, then close
                        dialogue_.closing=true;
                        dialogue_.wait_frames=ev.args.size()>=2?uint16_t(ev.args[0]|(uint16_t(ev.args[1])<<8)):0;
                        if(dialogue_.wait_frames)return;
                        stop_dialogue();return;
                    }
                    if(ev.opcode==0x87){dialogue_.visible_glyphs.clear();dialogue_.option_glyph_at.clear();break;} // CLEAR
                    if(ev.opcode==0xA1){dialogue_.no_char_sfx_20000000=true;break;}   // 0x8005563C
                    if(ev.opcode==0xA2){dialogue_.no_char_sfx_20000000=false;break;}  // 0x80055660
                    if(ev.opcode==0x96){dialogue_.option_glyph_at.push_back(uint16_t(dialogue_.visible_glyphs.size()));break;} // SEL
                    if(ev.opcode==0x97){ // MULTI: type byte, then one target per SEL
                        dialogue_.choice_targets.assign(ev.args.size()>1?ev.args.begin()+1:ev.args.end(),ev.args.end());
                        dialogue_.choice=0;dialogue_.waiting_for_choice=!dialogue_.choice_targets.empty();
                        if(dialogue_.waiting_for_choice)return;
                        break;
                    }
                    if(ev.opcode==0xAC&&ev.args.size()>=2){ // 0x80055C80: byte table[arg1] = arg2; 8..11 are 0x800C1B10..13
                        if(ev.args[0]==8&&ev.args[1]==6){   // main phase 6: Data's Save screen
                            // With a screen host (the 3DS save screen) the phase lasts until
                            // finish_save_screen(); without one the writer runs at once.
                            if(save_screen_host_){save_screen_open_=true;save_screen_frames_=1;}
                            else{
                                RuntimeSaveState st=make_save_state(0x80000000u|(uint32_t(stage_)<<8)|uint32_t(map_area_index_&0xFFu));
                                save_result_=(save_writer_&&save_writer_(st))?1:(save_writer_?-1:0);
                                save_screen_frames_=3;
                            }
                            stop_dialogue();return;
                        }
                        break;
                    }
                    if(ev.opcode==0xB2||ev.opcode==0xB3||ev.opcode==0xB4){dialogue_.pending_step_op=ev.opcode;return;}
                    if(ev.opcode==0xB5&&ev.args.size()>=4){ // 0x80056280: shield ok? / weapon full? picks the block
                        // Special weapons and the shield are not in the port: both read "done" (CANDIDATE),
                        // so the life-only text block runs.
                        const uint8_t target=ev.args[3];
                        if(target!=0xFF){
                            if(target>=(*message_banks_)[dialogue_.ref.bank].blocks.size()){stop_dialogue();return;}
                            dialogue_.ref.block=target;dialogue_cursor_->start_block(target);
                        }
                        break;
                    }
                    if((ev.opcode==0x9C||ev.opcode==0xA6)&&ev.args.size()>=4){
                        // 0x80055438: story flag (u16) set -> block arg3, else arg4. 0x80055A78:
                        // stage == arg1 and area == arg2 -> arg3, else arg4. 0xFF continues.
                        const bool take=ev.opcode==0x9C?story_flag(uint16_t(ev.args[0]|(uint16_t(ev.args[1])<<8)))
                                                       :(stage_==ev.args[0]&&map_area_index_==ev.args[1]);
                        const uint8_t target=take?ev.args[2]:ev.args[3];
                        if(target!=0xFF){
                            if(target>=(*message_banks_)[dialogue_.ref.bank].blocks.size()){stop_dialogue();return;}
                            dialogue_.ref.block=target;dialogue_cursor_->start_block(target);
                        }
                        break;
                    }
                    if(ev.opcode==0xBF&&ev.args.size()>=2){ // 0x80057408: jump to block arg2 (bank arg1 = 0)
                        if(ev.args[0]!=0||ev.args[1]>=(*message_banks_)[dialogue_.ref.bank].blocks.size()){stop_dialogue();return;}
                        dialogue_.ref.block=ev.args[1];dialogue_cursor_->start_block(ev.args[1]);break;
                    }
                    if(ev.opcode==0x99&&ev.args.size()>=2&&ev.args[0]!=0){
                        // 0x80055344 opens block arg2 in window slot arg1 (Data's menu: the "What do you
                        // want to do?" header in slot 1, closed again by block 0xE3). The port has one
                        // dialogue window: the side window is recorded, not drawn (CANDIDATE).
                        dialogue_.side_window_block=ev.args[1];break;
                    }
                    if(ev.opcode==0x99&&ev.args.size()>=2){ // CALL bank 0, block
                        if(ev.args[0]!=0||ev.args[1]>=(*message_banks_)[dialogue_.ref.bank].blocks.size()){stop_dialogue();return;}
                        dialogue_.call_stack.push_back({dialogue_.ref.block,uint16_t(dialogue_cursor_->token_index())});
                        dialogue_.ref.block=ev.args[1];dialogue_cursor_->start_block(ev.args[1]);break;
                    }
                    if((ev.opcode==0x9A||ev.opcode==0x9B)&&ev.args.size()>=2){ // 0x800553A8 / 0x800553F0
                        // The port's flag array covers 0x000..0x7FF; higher ids are dropped.
                        const uint16_t id=uint16_t(ev.args[0]|(uint16_t(ev.args[1])<<8));
                        if(id<kL3StoryFlagBytes*8u)set_story_flag(id,ev.opcode==0x9A);
                        break;
                    }
                    break; // window, colour, pad, portrait, sound-effect controls: presentation only
                }
                dialogue_.script_requests.push_back({dialogue_.ref,ev.opcode,ev.kind,ev.args});dialogue_.waiting_for_script=true; return;
            case MmlRuntimeEventKind::End:
            case MmlRuntimeEventKind::BlockEnd:
                if(dialogue_.source_controls_inline&&!dialogue_.call_stack.empty()){
                    const auto back=dialogue_.call_stack.back();dialogue_.call_stack.pop_back();
                    dialogue_.ref.block=back.first;dialogue_cursor_->seek(back.first,back.second);break;
                }
                // Tutorial messages: END is followed by CLOSE (0x84), which owns the close.
                if(dialogue_.source_controls_inline&&ev.kind==MmlRuntimeEventKind::End)break;
                stop_dialogue(); return;
        }
    }
}

void RuntimeSession::submit_contact_sample(const St00ContactSample& sample,const St00Type3ObjectBounds* bounds){
    const auto matches=match_st00_aux_records(area_.flow.aux,sample,bounds);
    for(const auto&m:matches)aux_triggers_.push_back({m.record_index,m.kind,sample});
}
std::vector<RuntimeAuxTrigger> RuntimeSession::take_aux_triggers(){auto out=std::move(aux_triggers_);aux_triggers_.clear();return out;}
RuntimeMapProbe RuntimeSession::probe_player_map()const{
    RuntimeMapProbe p; p.cell=runtime_map_find_cell(*map_,map_area_index_,player_position_.x,player_position_.z); p.in_area=p.cell.has_value();
    if(p.cell){
        p.idx=runtime_map_cell_idx(*map_,*p.cell);
        p.descriptor=runtime_map_cell_descriptor(*map_,*p.cell);
        p.contact_list_index=runtime_map_cell_contact_list_index(*map_,*p.cell);
        p.contact_groups=runtime_map_cell_contact_groups(*map_,*p.cell);
    }
    return p;
}
int32_t RuntimeSession::apply_retail_contact_resolution(const RuntimeRetailContactResolution& resolution){
    const int32_t result=l3_pl00_apply_contact_result_8004b414(&player_,resolution.result,&resolution.scratch);
    sync_primary_position_from_fixed();
    return result;
}
std::vector<RuntimeAudioRequest> RuntimeSession::take_audio_requests(){auto out=std::move(dialogue_.audio_requests);dialogue_.audio_requests.clear();return out;}
std::vector<RuntimeScriptRequest> RuntimeSession::take_script_requests(){auto out=std::move(dialogue_.script_requests);dialogue_.script_requests.clear();return out;}
void RuntimeSession::complete_audio(uint32_t id){if(dialogue_.active&&dialogue_.waiting_for_audio&&dialogue_.waiting_audio_id==id){dialogue_.waiting_for_audio=false;dialogue_.waiting_audio_id=0;}}
void RuntimeSession::resume_dialogue_script_wait(){if(dialogue_.active)dialogue_.waiting_for_script=false;}

void RuntimeSession::register_cutscene_completion(RuntimeCutsceneCompletionContract c){
    if(c.id==0)throw std::invalid_argument("cutscene contract id 0 is reserved");
    for(const auto* flags:{&c.flags_on,&c.flags_off})
        for(uint16_t flag:*flags)
            if(flag>=kL3StoryFlagBytes*8u)throw std::out_of_range("cutscene completion flag out of range");
    cutscene_contracts_[c.id]=std::move(c);
}
void RuntimeSession::begin_cutscene(uint32_t id){active_cutscene_id_=id;cutscene_skip_hold_frames_=0;camera_.owner=RuntimeCameraOwner::Script;invalidate_source_fade_scheduler_budget();}
void RuntimeSession::end_cutscene(){active_cutscene_id_.reset();cutscene_skip_hold_frames_=0;camera_.owner=RuntimeCameraOwner::Gameplay;camera_.transition_frame=camera_.transition_frames=0;update_gameplay_camera_target();camera_.current=camera_.target;}
bool RuntimeSession::cutscene_skippable()const{return active_cutscene_id_&&cutscene_contracts_.find(*active_cutscene_id_)!=cutscene_contracts_.end();}
bool RuntimeSession::apply_active_cutscene_completion(){
    if(!cutscene_skippable())return false;
    const auto c=cutscene_contracts_.at(*active_cutscene_id_);
    // Destination admission and fallible stage/work preparation precede every
    // completion side effect. Registered flag domains are already validated.
    if(c.destination_location){if(!transition_to_location(*c.destination_location,c.destination_position,c.destination_yaw))throw std::runtime_error("cutscene completion destination is not registered");}
    for(uint16_t f:c.flags_on) set_story_flag(f,true);
    for(uint16_t f:c.flags_off) set_story_flag(f,false);
    if(c.buster_enabled)l3_pl00_shot_enable_on(&player_);else l3_pl00_shot_enable_off(&player_);
    if(c.stop_dialogue)stop_dialogue();
    end_cutscene();return true;
}

void RuntimeSession::start_script_camera(const RuntimeCameraPose&t,uint16_t frames){camera_.owner=RuntimeCameraOwner::Script;camera_.start=camera_.current;camera_.target=t;camera_.transition_frame=0;camera_.transition_frames=frames;}
void RuntimeSession::release_script_camera(uint16_t frames){camera_.owner=RuntimeCameraOwner::Gameplay;camera_.start=camera_.current;update_gameplay_camera_target();camera_.transition_frame=0;camera_.transition_frames=frames;}
void RuntimeSession::update_gameplay_camera_target(){if(camera_.owner!=RuntimeCameraOwner::Gameplay)return;camera_.target.look_at=player_position_;camera_.target.look_at.y+=0x50;camera_.target.eye=player_position_;camera_.target.eye.y+=0x140;const uint16_t yaw=player_yaw();if(reference_tables_){const auto&t=reference_tables_->trig[yaw&0x0FFFu];camera_.target.eye.x+=int32_t((int64_t(t.sin_q12)*0x300)/4096);camera_.target.eye.z+=int32_t((int64_t(t.cos_q12)*0x300)/4096);}else{const double a=(double(yaw)/4096.0)*6.2831853071795864769;camera_.target.eye.x+=int32_t(std::lround(std::sin(a)*0x300));camera_.target.eye.z+=int32_t(std::lround(std::cos(a)*0x300));}camera_.target.yaw=yaw;}
void RuntimeSession::update_camera(){
    if(camera_.owner==RuntimeCameraOwner::Gameplay)update_gameplay_camera_target();
    if(camera_.owner==RuntimeCameraOwner::Gameplay&&reference_tables_&&map_area_index_<active_map().areas.size()){
        // 0x1F800074 writers: boot 0x8001326C and the area load 0x8001F4C0
        // (event byte 0x800C4C48 clear) store 0; only scene-camera commands
        // 0x20/0x21/0x22 (0x8003697C/0x800369C0/0x80036A1C) store 0/1/2, and
        // the phase-6 context mirrors those. Without a script value it is 0.
        source_gameplay_camera_.scratch_shift_1f800074=source_event_phase6_context_.byte_1f800074.value_or(0);
        if(!source_gameplay_camera_.initialized){
            // 0x80038648 runs from the area-load callback; its 0x800397E8 tail
            // clears player +0x44D (0x800B55FD). The follow update starts on
            // the next tick.
            source_gameplay_camera_init_80038648(source_gameplay_camera_,*reference_tables_,
                rds16w(player_,0x14),rds16w(player_,0x18));
            player_.bytes[0x44D]=0;
        } else if(!source_gameplay_camera_blend_80038894(source_gameplay_camera_,*reference_tables_,player_,
                      st03_event8_.active)){   // 0x800C4C48 != 0 while an event runs (CANDIDATE: event 8 only)
            source_gameplay_camera_update_80038894(source_gameplay_camera_,*reference_tables_,
                player_,active_map(),map_area_index_);
        }
    }
    if(camera_.transition_frames&&camera_.transition_frame<camera_.transition_frames){++camera_.transition_frame;const uint32_t n=camera_.transition_frame,d=camera_.transition_frames;camera_.current.eye=lerp_vec(camera_.start.eye,camera_.target.eye,n,d);camera_.current.look_at=lerp_vec(camera_.start.look_at,camera_.target.look_at,n,d);camera_.current.yaw=uint16_t(lerp_i32(camera_.start.yaw,camera_.target.yaw,n,d));}
    else camera_.current=camera_.target;
}

void RuntimeSession::reset_conditional_spawns(){
    conditional_spawn_objects_={};conditional_spawn_flags_.clear();conditional_spawn_pending_.reset();
    conditional_spawn_qualifier_=-1;conditional_spawn_active_=false;
    ++conditional_spawn_revision_;
    if(!area_.conditional_spawns)return;
    // The proved C0/21 initializer allocates E0/00. Do not enable it merely
    // because an unrelated room has rectangular metadata.
    for(const auto& instance:area_.stage.instances){
        const auto& o=instance.object;
        if(o.source_class==0xC0 && o.subtype==0x21){conditional_spawn_active_=true;break;}
    }
}
void RuntimeSession::note_conditional_object_released(size_t index){
    if(index>=conditional_spawn_flags_.size())return;
    const auto flag=conditional_spawn_flags_[index];
    if(flag!=0&&flag<kL3StoryFlagBytes*8u)set_story_flag(static_cast<uint16_t>(flag),true);
}
void RuntimeSession::update_conditional_spawns(){
    if(!conditional_spawn_active_ || !area_.conditional_spawns)return;
    const auto& area=*area_.conditional_spawns;
    if(conditional_spawn_pending_){
        const auto index=*conditional_spawn_pending_;
        const auto& region=area.regions.at(index);
        StageObjectList admitted;
        std::vector<uint32_t> flags;
        admitted.records.reserve(region.records.size());
        for(const auto& record:region.records){
            if(record.predicate!=0 && story_flag(static_cast<uint16_t>(record.predicate)))continue;
            admitted.records.push_back(record.object);flags.push_back(record.predicate);
        }
        conditional_spawn_objects_=std::move(admitted);conditional_spawn_flags_=std::move(flags);
        conditional_spawn_qualifier_=static_cast<int8_t>(region.qualifier);
        conditional_spawn_pending_.reset();++conditional_spawn_revision_;
        return; // source state2 cannot scan a second gate on this tick.
    }
    const auto selected=st00_spawn_selection(area,conditional_spawn_qualifier_,
        static_cast<int16_t>(player_position_.x),static_cast<int16_t>(player_position_.z));
    if(selected){
        conditional_spawn_objects_.records.clear();conditional_spawn_flags_.clear();++conditional_spawn_revision_;
        conditional_spawn_pending_=selected; // source state1 -> state2 next tick.
    }
}

void RuntimeSession::bind_source_event_profile(SourceEventPollProfile profile,int8_t stage){
    // Validate before publishing. The loader validates the owner's serialized
    // package; this API also rejects incompatible manually constructed profiles.
    if(profile.decoder!=1||profile.source_stage!=0||stage!=profile.source_stage||
       profile.records.size()>kSourceEventPollMaximumRecords)
        throw std::invalid_argument("unsupported source event profile");
    for(const auto& record:profile.records)if(record.flag>=2048)
        throw std::invalid_argument("source event flag outside bank");
    auto prepared=std::make_shared<const SourceEventPollProfile>(std::move(profile));
    source_event_profile_=std::move(prepared);source_event_stage_=stage;
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_loop_snapshot_.reset();source_loop_snapshot_admitted_=false;source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    source_event_phase6_context_.scratch_half_1f800002.reset();
}
void RuntimeSession::bind_source_event_state(SourceEventWork work,SourceEventFlagSnapshot flags,
    std::optional<int16_t> hp,std::optional<int8_t> transition,std::optional<int16_t> busy)noexcept{
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_event_work_=work;source_event_flags_=flags;
    source_loop_snapshot_admitted_=false;source_loop_snapshot_status_=SourceLoopSnapshotStatus::NeedsConstructorReceipt;
    source_fade_context_={};source_fade_intents_={};
    source_fade_callback_={};source_fade_endpoint_hold_.reset();
    source_event_phase5_context_={};
    source_event_phase6_context_={};source_handoff_display_.reset();source_scene_actor40_initializer_globals_={};
    source_fade_intents_.initialized=source_fade_profile_.has_value();
    // Copy only independently known semantic IDs. Original MSB storage must
    // first be converted with source_event_flags_from_original().
    for(size_t i=0;i<source_event_flags_.values.size();++i){
        const auto known=source_event_flags_.known[i];
        story_flags_[i]=uint8_t((story_flags_[i]&uint8_t(~known))|(flags.values[i]&known));
    }
    update_source_event_globals(hp,transition,busy);source_event_result_={};
}
void RuntimeSession::update_source_event_globals(std::optional<int16_t> hp,
    std::optional<int8_t> transition,std::optional<int16_t> busy)noexcept{
    source_event_hp_=hp;source_event_transition_=transition;source_event_busy_=busy;
    auto& fade=source_fade_context_.work_80098a68;
    fade.known[10]=fade.known[11]=busy.has_value();
    if(busy) {
        const uint16_t bits=static_cast<uint16_t>(*busy);
        fade.raw[10]=uint8_t(bits);fade.raw[11]=uint8_t(bits>>8);
    }
}
bool RuntimeSession::bind_source_fade_profile(SourceFadeStartupProfile profile) noexcept {
    // Rebinding may not erase a pending callback owner's work or receipts.
    if(source_fade_intents_.count||source_fade_callback_.running)return false;
    source_fade_profile_=profile;source_fade_intents_.initialized=true;
    return true;
}

SourceFadeCallbackResult RuntimeSession::service_source_fade_scheduler() noexcept {
    auto result=source_fade_callback_.running
        ?advance_source_fade_callback(source_fade_context_,source_fade_callback_,source_fade_endpoint_hold_)
        :acknowledge_source_fade_scheduler_intent(source_fade_context_,source_fade_intents_,source_fade_callback_,source_fade_endpoint_hold_);
    if(result.committed) {
        const auto& work=source_fade_context_.work_80098a68;
        if(work.known[10]&&work.known[11]) {
            const uint16_t bits=uint16_t(work.raw[10])|(uint16_t(work.raw[11])<<8);
            source_event_busy_=static_cast<int16_t>(bits<=32767?int32_t(bits):int32_t(bits)-65536);
        }
    }
    return result;
}
void RuntimeSession::bind_source_event_phase5_profile(SourceEventPhase5Profile profile) noexcept {
    source_effect_dispatch_lease_.invalidate();source_effect_dispatch_profile_.reset();source_prop_lift_profile_.reset();invalidate_source_prop_foreign_globals(source_prop_foreign_globals_);
    source_event_phase5_profile_=profile;source_event_phase5_resources_={};
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_loop_snapshot_.reset();source_loop_snapshot_admitted_=false;source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    source_event_phase5_context_={};source_event_phase6_context_={};source_handoff_display_.reset();source_scene_actor40_initializer_globals_={};source_event_phase6_profile_.reset();
}
SourceEventPhase5ResourceStatus RuntimeSession::bind_source_event_phase5_resources() noexcept {
    source_effect_dispatch_lease_.invalidate();
    if(!source_event_phase5_profile_){source_event_phase5_resources_={};return SourceEventPhase5ResourceStatus::NeedsProfile;}
    source_event_phase5_resources_=l3::bind_source_event_phase5_resources(*source_event_phase5_profile_,area_.ebd);
    return source_event_phase5_resources_.status();
}
bool RuntimeSession::bind_source_event_phase6_profile(SourceEventPhase6Profile profile) noexcept {
    if(source_event_phase6_context_.awaiting_camera_8001ec0c||source_event_phase6_context_.awaiting_timeline_8001f070||
        source_event_phase6_context_.awaiting_caller_801011e8||!profile.initialized||profile.camera_program_token!=0x8011af4cu||
        profile.callback_table_token!=0x8011b2e8u)return false;
    source_event_phase6_profile_=profile;return true;
}
std::optional<SourceEventSceneOverlayPresentation> RuntimeSession::source_event_scene_overlay() const noexcept {
    if(!source_event_work_||source_event_work_->active00()==0||source_event_work_->event01()!=1||
        source_event_work_->phase04()!=6||!source_event_phase5_profile_||!source_event_phase6_profile_||
        !source_event_phase5_resources_.matches(*source_event_phase5_profile_)||
        !source_event_phase5_resources_.resident_in(area_.ebd)||!source_event_phase6_context_.scene_overlay_pending)return std::nullopt;
    if(source_event_scene_overlay_generation_.value==0)return std::nullopt;
    auto out=source_event_phase6_context_.scene_overlay_pending;out->lease.native_owner=this;
    out->lease.generation=source_event_scene_overlay_generation_.value;return out;
}
bool RuntimeSession::acknowledge_source_event_scene_overlay(SourceEventSceneOverlayLease lease) noexcept {
    if(lease.native_owner!=this||lease.generation==0||lease.generation!=source_event_scene_overlay_generation_.value)return false;
    const auto pending=source_event_scene_overlay();
    if(!pending||pending->lease.serial!=lease.serial)return false;
    return acknowledge_source_event_scene_overlay_80100614(source_event_phase6_context_,lease.serial);
}
SceneE0FirstUpdatePass RuntimeSession::service_diagnostic_scene_e0_first_updates(const SceneE0Resources& resources) noexcept {
    SceneE0FirstUpdatePass out;
    if(!source_event_phase5_profile_||!source_event_phase5_resources_.matches(*source_event_phase5_profile_)||
        !source_event_phase5_resources_.resident_in(area_.ebd)||!resources.resident_in(area_.ebd)){
        out.status=SceneE0Status::NeedsResourceOwnership;return out;
    }
    // Validate the live roster on every sweep, including sweeps without an
    // auxiliary release. An unsupported unchecked producer revokes the bound.
    (void)prepare_source_prop_foreign_release(source_prop_foreign_globals_,0x800bf578u,
        source_event_scene_overlay_generation_.value,source_event_phase5_context_.pool_e0);
    const auto& occupied=source_event_phase5_context_.pool_e0.used[0];
    if(!occupied)return out;
    out.status=SceneE0Status::NotScheduled;
    for(size_t i=0;i<out.slots.size();++i){
        auto& result=out.slots[i];
        if((*occupied&(0x80000000u>>i))==0){result.status=SceneE0Status::NotScheduled;continue;}
        result=initialize_scene_e0_first_update_80112bdc(source_event_phase5_context_.pool_e0.slots[i],resources,area_.ebd);
        if(result.committed){++out.initialized_count;out.status=SceneE0Status::Initialized;}
        else if(result.status!=SceneE0Status::NotScheduled){++out.held_count;if(out.initialized_count==0)out.status=result.status;}
    }
    return out;
}

std::optional<SourceEventHandoffTransitionIntent> RuntimeSession::source_area_handoff() const noexcept {
    const auto& pending=source_event_phase6_context_.transition_pending;
    if(!pending || pending->source_generation!=source_event_scene_overlay_generation_.value ||
       !source_event_phase5_profile_ || !source_event_phase5_resources_.resident_in(area_.ebd))return std::nullopt;
    return pending;
}
std::optional<uint64_t> RuntimeSession::source_handoff_display_generation() const noexcept {
    if (!source_event_consumers_bound_ || !source_event_work_ || source_handoff_display_ ||
        !source_event_phase5_profile_ ||
        !source_event_phase5_resources_.matches(*source_event_phase5_profile_) ||
        !source_event_phase5_resources_.resident_in(area_.ebd) ||
        source_event_result_.phase6_consumer_status != SourceEventPhase6Status::NeedsHandoffDisplayOwner)
        return std::nullopt;
    const auto& work = *source_event_work_;
    if (!work.known[0] || !work.known[1] || !work.known[4] ||
        !work.active00() || work.event01() != 1 || work.phase04() != 7)
        return std::nullopt;
    return source_event_scene_overlay_generation_.value;
}
bool RuntimeSession::can_commit_source_area_handoff() const noexcept {
    const auto intent = source_area_handoff();
    if (!intent || intent->source_function != 0x80101274u || intent->source_stage != 0 ||
        !intent->known[13] || intent->raw[13] != intent->source_stage ||
        !intent->known[15] || intent->raw[15] != intent->destination_area ||
        intent->destination_area == map_area_index_ || !registered_area(intent->destination_area))
        return false;
    // The existing area adapter invalidates outgoing transport owners. Do not
    // discard the source type-2 audio callback by treating a successful load
    // as its completion. Native load/audio overlap remains unimplemented.
    if (!source_event_commands_.initialized || !source_event_command_result_.committed ||
        source_event_commands_.count > source_event_commands_.records.size())
        return false;
    for (size_t i = 0; i < source_event_commands_.count; ++i) {
        const auto& record = source_event_commands_.records[i];
        for (size_t lane = 0; lane < 12; ++lane)
            if (!record.known[lane]) return false;
        const auto word = [&record](size_t at) noexcept {
            uint32_t value = 0;
            for (size_t byte = 0; byte < 4; ++byte)
                value |= uint32_t(record.raw[at + byte]) << (8 * byte);
            return value;
        };
        if (word(0) == 2 && word(8) == 1) return false;
    }
    auto prepared_player = player_;
    auto prepared_known = source_event_player_known_;
    return apply_source_handoff_spawn_80015ee8(*intent,
        source_event_scene_overlay_generation_.value, prepared_player, prepared_known, true);
}
bool RuntimeSession::commit_source_area_handoff() {
    if (!can_commit_source_area_handoff()) return false;
    const auto intent = *source_area_handoff();
    auto prepared_player = player_;
    auto prepared_known = source_event_player_known_;
    const auto prepared_animation_record = player_animation_record_request_;
    const uint64_t source_generation=source_event_scene_overlay_generation_.value;
    if (!apply_source_handoff_spawn_80015ee8(intent,
            source_event_scene_overlay_generation_.value, prepared_player, prepared_known, true))
        return false;
    auto prepared_flags=source_event_flags_;
    // The admitted ST00 loader prefix has an exact destination-area branch.
    // Area1 writes player+44E=1 and sets the low two player-state bits; it does
    // not manufacture geometry, actor, camera or audio initialization.
    if(!apply_source_st00_area_event_prefix(0,static_cast<int8_t>(intent.destination_area),
            prepared_flags,prepared_player).committed)return false;
    prepared_known[0]=1;prepared_known[0x44e]=1;
    const RuntimeVec3i spawn{rds16w(prepared_player, 0x14), rds16w(prepared_player, 0x16),
                            rds16w(prepared_player, 0x18)};
    // 800158A8 passes argument6=1 for this new-area branch. Its heading is
    // source transition+18 (intent lanes10/11), not an inspection-camera yaw.
    if (!transition_to_area(intent.destination_area, spawn, rd16w(prepared_player, 0x56)))
        return false;
    player_ = prepared_player;
    source_event_player_known_ = prepared_known;
    source_event_flags_=prepared_flags;
    player_animation_record_request_ = prepared_animation_record;
    sync_primary_position_from_fixed();
    // Discard only the old area's observation. The diagnostic reset also
    // clears velocity/actions, which are not stores of original 80015EE8.
    player_contact_ = {};
    update_gameplay_camera_target();
    camera_.current = camera_.target;
    // The source handoff wrote status2 at 800C356C. Original callback80015840
    // clears it at800158CC only after transport, spawn and gameplay-camera
    // initialization. transition_to_area invalidates the outgoing global owner,
    // so publish a new known zero strictly from this successful native receipt.
    std::optional<int8_t> completed_transition_status=2;
    const SourceAreaLoadCompletionReceipt load_receipt{
        this,source_generation,intent.destination_area,0x80015840u,0x80038648u,
        true,true,true};
    if(!acknowledge_source_area_load_80015840(intent,load_receipt,this,completed_transition_status))
        throw std::logic_error("source area load completion receipt rejected after commit");
    source_event_transition_=completed_transition_status;
    return true;
}
void RuntimeSession::update_source_door_event(){
    // 0x8003C4EC calls 0x80050C2C after the player update when flag 0x200 is
    // clear. While a request waits, the source player is owned by event 0.
    // Event 0 keeps +0xBD nonzero while it owns the player, so 0x80050C2C
    // returns before its switch; the explicit check keeps a stale request out.
    if(source_door_request_||source_exit_request_||source_door_event0_.active||story_flag(0x200))return;
    const auto query=runtime_player_event_primitive_800514fc(*map_,map_area_index_,player_,
        reference_tables_?&*reference_tables_:nullptr);
    source_door_result_=evaluate_source_door_event_80050c2c(query,player_,area_.flow.aux,
        story_flags_.data(),story_flags_.size());
    if(source_door_result_.flag_set)set_story_flag(*source_door_result_.flag_set,true);
    if((source_door_result_.status==SourceDoorStatus::ExitRequested||source_door_result_.status==SourceDoorStatus::LoadRequested)&&
       source_door_result_.request){
        // Type 1 (walk-through exit): 356C = 0xFF, no event 0; the main loop
        // loads the area at once.
        source_exit_request_=source_door_result_.request;++source_door_generation_;
        if(source_door_result_.status==SourceDoorStatus::LoadRequested&&source_exit_request_->raw[25]==21){
            // Phase 3 subphase 3 with 356C = 2 and 3571 = 21 (>= 0x10): player
            // +6 |= 3, +0x110/+0x111 = 0, then fade 21; subphase 4 waits for it.
            source_fade_type21_player_06_=player_.bytes[6];
            player_.bytes[6]=uint8_t(player_.bytes[6]|3u);player_.bytes[0x110]=0;player_.bytes[0x111]=0;
            start_source_fade_type21(source_fade_type21_);source_leave_fade_=1;
            auto& w=source_fade_context_.work_80098a68;
            w.raw[10]=w.raw[11]=0xFF;w.known[10]=w.known[11]=1;   // busy 0xFFFF
        }
        return;
    }
    if(source_door_result_.request){
        source_door_request_=source_door_result_.request;++source_door_generation_;
        // 0x7B0 is polled by ST00 0x80100598; 0x8001DDE4 starts event 0 with
        // its work zeroed (CANDIDATE: started in the requesting frame).
        source_door_event0_={};source_door_event0_.active=true;
        source_door_event0_.lanes=source_door_request_->raw;
    }
}
std::optional<SourceEventHandoffTransitionIntent> RuntimeSession::source_door_transition() const noexcept {
    // A walk-through exit (356C = 0xFF) is offered at once, same stage only.
    if(source_exit_request_){
        if(source_exit_request_->raw[20]==2&&source_leave_fade_==1)return std::nullopt;   // fade 21 running
        auto t=source_door_transition_intent(*source_exit_request_,source_door_generation_);
        if(t.source_stage!=stage_)return std::nullopt;
        return t;
    }
    // Offered while event 0 substate 6 waits for the loader (356C == 1).
    const auto& e=source_door_event0_;
    if(!source_door_request_||!e.active||e.phase!=1||e.substate!=6||e.status_356c!=1||source_leave_fade_!=2)return std::nullopt;
    return source_door_transition_intent(*source_door_request_,source_door_generation_);
}
bool RuntimeSession::can_commit_source_door_transition() const noexcept {
    const auto intent=source_door_transition();
    if(!intent||!reference_tables_||!intent->known[15]||intent->destination_area==map_area_index_||
       !registered_area(intent->destination_area))return false;
    auto player=player_;SourceEventPlayerKnown known{};known.fill(1);
    if(source_exit_request_)return apply_source_handoff_spawn_80015ee8(*intent,intent->source_generation,player,known,true);
    return apply_source_handoff_spawn_80015ee8(*intent,intent->source_generation,player,known,true)&&
           apply_source_door_arrival_80048898(*intent,*reference_tables_,player);
}
bool RuntimeSession::commit_source_door_transition() {
    if(!can_commit_source_door_transition())return false;
    const auto intent=*source_door_transition();
    auto prepared=player_;auto known=source_event_player_known_;
    if(!source_event_consumers_bound_)known.fill(1);
    // Loader spawn: 800158A8 passes argument6=1 for a new area.
    if(!apply_source_handoff_spawn_80015ee8(intent,intent.source_generation,prepared,known,true))return false;
    if(source_exit_request_){
        // Walk-through exit: the spawn is the arrival; the player keeps its state.
        const RuntimeVec3i at{rds16w(prepared,0x14),rds16w(prepared,0x16),rds16w(prepared,0x18)};
        const bool load=source_exit_request_->raw[20]==2;const uint8_t arrival=source_exit_request_->raw[24];
        const auto fade_profile=source_fade_profile_;const auto fade_context=source_fade_context_;
        const auto fade_intents=source_fade_intents_;const auto fade_callback=source_fade_callback_;
        const auto fade_hold=source_fade_endpoint_hold_;
        if(!transition_to_area(intent.destination_area,at,rd16w(prepared,0x56)))return false;
        source_fade_profile_=fade_profile;source_fade_context_=fade_context;source_fade_intents_=fade_intents;
        source_fade_callback_=fade_callback;source_fade_endpoint_hold_=fade_hold;
        if(load){
            // The load respawns the player (CANDIDATE: +6 restored); subphase 0
            // of the new area fades 0x3570 (2).
            prepared.bytes[6]=source_fade_type21_player_06_;
            if(arrival!=0xFF)(void)start_source_fade_80017c30(arrival);
        }
        player_=prepared;
        if(source_event_consumers_bound_)source_event_player_known_=known;
        sync_primary_position_from_fixed();player_contact_={};
        source_exit_request_.reset();
        update_gameplay_camera_target();camera_.current=camera_.target;
        return true;
    }
    // Event 0 substate 8 targets; the state-3 copy runs here too so the
    // spawn and previous pose are the arrival (it repeats every frame).
    if(!apply_source_door_arrival_80048898(intent,*reference_tables_,prepared))return false;
    prepared.bytes[8]=3;prepared.bytes[9]=1;
    const RuntimeVec3i spawn{rds16w(prepared,0x14),rds16w(prepared,0x16),rds16w(prepared,0x18)};
    auto event=source_door_event0_;
    // The fade work 0x80098A68 is global: the leave fade's black plane stays
    // through the load.
    const auto fade_profile=source_fade_profile_;const auto fade_context=source_fade_context_;
    const auto fade_intents=source_fade_intents_;const auto fade_callback=source_fade_callback_;
    const auto fade_hold=source_fade_endpoint_hold_;
    if(!transition_to_area(intent.destination_area,spawn,rd16w(prepared,0x56)))return false;
    source_fade_profile_=fade_profile;source_fade_context_=fade_context;source_fade_intents_=fade_intents;
    source_fade_callback_=fade_callback;source_fade_endpoint_hold_=fade_hold;
    source_leave_fade_=0;
    // Phase 3 subphase 0 of the new area (0x8001594C): fade 0x3570 unless 0xFF.
    if(event.lanes[24]!=0xFF)(void)start_source_fade_80017c30(event.lanes[24]);
    player_=prepared;
    if(source_event_consumers_bound_){
        for(const size_t at:{size_t(8),size_t(9)})known[at]=1;
        source_event_player_known_=known;
    }
    sync_primary_position_from_fixed();
    player_contact_={};
    // Loader: 356C 1 -> 2 (substate 6), 3 (substate 7), 0, then substate 8.
    // Each is one counted event frame here; the PS1 CD load spends more
    // (CANDIDATE), which shortens the second walk there.
    event.status_356c=2;++event.substate;++event.counter;
    event.status_356c=3;++event.substate;++event.counter;
    event.status_356c=0;++event.camera_requests;++event.substate;++event.counter;
    source_door_event0_=event;
    update_gameplay_camera_target();camera_.current=camera_.target;
    return true;
}
bool RuntimeSession::bind_st03_event8_profile(St03Event8Profile profile) noexcept {
    if(!profile.loaded)return false;
    st03_event8_profile_=std::move(profile);
    return true;
}
void RuntimeSession::update_st03_event8(const RuntimeInputFrame& in){
    st03_event8_step_={};
    st03_pressed_psx_mask_=in.pressed_psx_mask;   // the objects' 0x8001DE84 reads it later this frame
    // Other stages' door locks: the area-setup routine ends with them (ST04
    // 0x8010042C -> 0x8010044C, ST0C 0x80100DCC -> 0x80100DE8), so they run on
    // every area load (row 0x800C1B62 = 0, CANDIDATE).
    if(stage_!=3&&stage_door_locks_&&!stage_door_locks_->rows.empty()&&
       (!stage_door_locks_applied_||int(map_area_index_)!=stage_door_locks_area_)){
        apply_stage_door_locks(*stage_door_locks_,0,[&](uint16_t f){return story_flag(f);},[&](uint16_t f,bool v){set_story_flag(f,v);});
        stage_door_locks_applied_=true;stage_door_locks_area_=int(map_area_index_);
    }
    // Stage / area loads into ST03: the door locks (0x801007B4, called at the
    // end of the area-setup routine 0x80100524, so on every area load: after
    // flag 0 the north gate 0x7E1 opens on the next one), the area loader's
    // 0x1FF clear (0x8001F554) on every load, then the area-enter call 0x8010089C until it sets 0x1FF; the
    // per-area update (area 1: 0x80100990) runs only once 0x1FF is set.
    const bool field_stage=stage_==3||stage_==4||stage_==5||stage_==6||stage_==9||stage_==0x0C;
    const int area_key=field_stage?int(map_area_index_):-1;
    const bool loaded_now=area_key!=st03_area_key_;
    if(loaded_now){
        const auto flag=[&](uint16_t f){return story_flag(f);};
        const auto set=[&](uint16_t f,bool v){set_story_flag(f,v);};
        if(stage_==3&&area_key>=0&&st03_event8_profile_)
            st03_stage_init_door_locks_801007b4(*st03_event8_profile_,0,flag,set);   // 0x800C1B62 = 0 (CANDIDATE)
        if(stage_==4&&area_key>=0)
            st04_area_setup_doors_80100268(area_.flow.aux,uint8_t(area_key),0,flag);   // 0x800C1B62 = 0 (CANDIDATE)
        if(area_key>=0)set_story_flag(0x1FF,false);
        st03_area_key_=area_key;
    }
    // The area-enter call runs from the frame after the load (oracle: the
    // locks at frame 2167, 0x1FF at 2168).
    if(stage_==3&&!loaded_now&&!story_flag(0x1FF))
        st03_area_enter_ported_=st03_area_enter_8010089c(uint8_t(map_area_index_),0,   // block +4 = 0 (CANDIDATE)
            [&](uint16_t f){return story_flag(f);},[&](uint16_t f,bool v){set_story_flag(f,v);});
    if(stage_==4&&!loaded_now&&!story_flag(0x1FF))   // 0x80101AC4 (area 0) / 0x80101B24 (shops)
        st04_area_enter(uint8_t(map_area_index_),[&](uint16_t f){return story_flag(f);},[&](uint16_t f,bool v){set_story_flag(f,v);});
    if(stage_==4&&story_flag(0x1FF)&&map_area_index_==0){
        if(st04_area0_state_>=10&&st04_area0_state_<=12){
            // S7: states 10..12 (the sneak line, 0x60F / 0x610, then set 28 on flag 32).
            St04SneakInputs si;si.player_z=rds16w(player_,0x18);si.player_action=player_.bytes[9];
            if(st04_area0_state_==11){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);si.player_ready=ready&&*ready;}
            si.flag_60f=story_flag(0x60F);si.flag_610=story_flag(0x610);si.flag_32=story_flag(32);
            const auto sn=st04_area0_sneak_step(st04_area0_state_,st04_area0_byte05_,si);
            if(sn.player_state_30){player_.bytes[8]=3;player_.bytes[9]=0;player_.bytes[0x448]=48;player_.bytes[0x0C]=0;}
            if(sn.flag_set)set_story_flag(*sn.flag_set,true);
            if(sn.object_set){st03_area1_object_set_=*sn.object_set;spawn_st03_object_set(*sn.object_set);}
        }else{
        const auto a0=st04_area0_setup_step(st04_area0_state_,[&](uint16_t f){return story_flag(f);});
        for(uint8_t i=0;i<a0.flag_set_count;++i)set_story_flag(a0.flags_set[i],true);
        if(a0.flag_clear)set_story_flag(*a0.flag_clear,false);
        if(a0.object_set){st03_area1_object_set_=*a0.object_set;spawn_st03_object_set(*a0.object_set);}
        // Flag 70 without 32: 0x8001EB98 x4 (0x8010C9DC), unreferenced spawns into free pool
        // entries (taken from the top here); records 2 and 3 get record 1's position at +0xC4.
        if(a0.extra_spawns_unported&&st03_event8_profile_&&st03_event8_profile_->st04_kid_spawns.size()==4){
            st04_area0_byte05_=0;
            const auto& rs=st03_event8_profile_->st04_kid_spawns;
            int next=int(kSt03ObjectSlots)-1;
            for(size_t k=0;k<4;++k){
                while(next>=0&&st03_objects_[size_t(next)].w.live)--next;
                if(next<0)break;
                spawn_st03_record(rs[k],next);
                const St04KidKind kinds[3]={St04KidKind::Jim,St04KidKind::Bensley,St04KidKind::Osh};
                if(k<3&&rs[k].subtype==2){st04_kids_[size_t(next)]=make_st04_kid(kinds[k]);
                    if(k>0)st04_kids_[size_t(next)]->point_c4=rs[0].position;}
                --next;
            }
        }
        }
    }else if(stage_!=4||loaded_now)st04_area0_state_=0;
    if(stage_==4&&story_flag(0x1FF)&&map_area_index_==1){
        const auto a1=st04_area1_setup_step(st04_area1_state_,[&](uint16_t f){return story_flag(f);});
        for(uint8_t i=0;i<a1.object_set_count;++i){st03_area1_object_set_=a1.object_sets[i];spawn_st03_object_set(a1.object_sets[i]);}
    }else if(stage_!=4||loaded_now)st04_area1_state_=0;
    if(stage_==5){
        // S8a: the area-enter call (0x80130970[area]) sets 0x1FF from the frame after
        // the load (its later-story branches, flags 0x200+, are not ported: CANDIDATE).
        if(loaded_now){st05_area0_state_=0;st05_area1_state_=0;}
        else if(!story_flag(0x1FF))set_story_flag(0x1FF,true);
        else if(map_area_index_==0){
            const auto a0=st05_area0_update_80106ccc(st05_area0_state_,[&](uint16_t f){return story_flag(f);});
            if(a0.object_set){st03_area1_object_set_=*a0.object_set;spawn_st03_object_set(*a0.object_set);}
            if(a0.release_objects_1_2)for(size_t k:{size_t(1),size_t(2)}){st03_objects_[k]={};st03_object_current_[k]=nullptr;}
            if(a0.start_event==0x0C&&st05_event12_profile_){st03_event8_=start_st03_s6_event(0x0C);st05_controllers_={};}
            if(a0.spawn_tron_dog)spawn_st05_tron_dog();
            // State 1 (0x80106DC4) runs from 0x8001D990 only while no event is up (0x800C4C48 == 0).
            if(!st03_event8_.active&&!st05_event_busy_){
                const auto s1=st05_area0_state1_80106dc4(st05_area0_state_,[&](uint16_t f){return story_flag(f);});
                if(s1.start_event5&&st05_event5_profile_&&st05_event5_profile_->loaded){
                    st03_event8_=start_st03_s6_event(5);
                    set_story_flag(1,true);
                    // 0x8001E4C4(0x801309B4, row 13): the door list's flag-1 row.
                    if(stage_door_locks_&&stage_door_locks_->rows.size()>13)
                        source_door_locks_8001e4c4(stage_door_locks_->doors,stage_door_locks_->rows[13],[&](uint16_t f,bool v){set_story_flag(f,v);});
                    for(size_t k:{size_t(1),size_t(2)}){st03_objects_[k]={};st03_object_current_[k]=nullptr;}   // 0x80105E2C(1), (2)
                }
            }
        }
        else if(map_area_index_==1&&!st03_event8_.active&&!st05_event6_.ev.active&&st05_area1_state_>=2){
            // S10: area 1 states 2..5 (0x80106E38).
            const auto a1=st05_area1_late_80106e38(st05_area1_state_,[&](uint16_t f){return story_flag(f);});
            if(a1.flag_set)set_story_flag(*a1.flag_set,true);
            const auto row=[&](size_t r){if(stage_door_locks_&&stage_door_locks_->rows.size()>r)
                source_door_locks_8001e4c4(stage_door_locks_->doors,stage_door_locks_->rows[r],[&](uint16_t f,bool v){set_story_flag(f,v);});};
            if(a1.door_row_14)row(14);
            if(a1.door_row_15)row(15);
            if(a1.object_set){st03_area1_object_set_=*a1.object_set;spawn_st03_object_set(*a1.object_set);}
            if(a1.start_event6&&st05_event6_profile_&&st05_event6_profile_->loaded){st05_event6_={};st05_event6_.ev.active=true;st05_event6_.ev.event=6;}
            // a1.event7_unported: event 7 follows the first Tron fight (out of 1.0 scope).
        }
        else if(map_area_index_==1&&!st03_event8_.active){
            // S9: area 1's update 0x80106E38 (from 0x8001D990, only while no event is up).
            const auto a1=st05_area1_80106e38(st05_area1_state_,[&](uint16_t f){return story_flag(f);});
            if(a1.door_row_14&&stage_door_locks_&&stage_door_locks_->rows.size()>14)   // 0x80130A2C = row 14
                source_door_locks_8001e4c4(stage_door_locks_->doors,stage_door_locks_->rows[14],[&](uint16_t f,bool v){set_story_flag(f,v);});
            if(a1.event14_scene==1&&st05_event14_profile_&&st05_event14_profile_->loaded){
                st03_event8_=start_st03_s6_event(14);st03_event8_.scene=1;st05_event14_tasks_={};
            }
            if(a1.event14_scene==2&&st05_event14_profile_&&st05_event14_profile_->loaded){st03_event8_=start_st03_s6_event(14);st03_event8_.scene=2;}
            // States 2..5 (events 6 / 7) are S10: not run (CANDIDATE: the area waits).
        }
    }
    if(stage_==6){
        // S8b: area enter sets 0x1FF from the frame after the load (CANDIDATE, as for ST05).
        if(loaded_now){st06_area_state_=0;st06_guards_={};}
        else if(!story_flag(0x1FF))set_story_flag(0x1FF,true);
        else if(map_area_index_==0){
            const auto a0=st06_area0_update_80100804(st06_area_state_,[&](uint16_t f){return story_flag(f);});
            if(a0.object_set){st03_area1_object_set_=*a0.object_set;spawn_st03_object_set(*a0.object_set);}
            if(a0.flag_set)set_story_flag(*a0.flag_set,true);
            if(a0.event98_unported&&st06_event_profile_&&st06_event_profile_->loaded98)st03_event8_=start_st03_s6_event(98);
            if(a0.guards_to_v3)for(size_t k:{size_t(3),size_t(4)}){
                auto& o=st03_objects_[k];if(!o.w.live)continue;
                o.w.byte_03=k==3?1:0;o.w.state_08=0;o.w.byte_0c=0;
                st03_object_set_variant(o,3,st03_event8_profile_&&st03_event8_profile_->generic_classes?&*st03_event8_profile_->generic_classes:nullptr);
                o.generic=false;o.w.flags_00|=2u;st06_guards_[k]=St06Guard{};
            }
            if(a0.start_event13&&st06_event_profile_){st03_event8_=start_st03_s6_event(13);st06_controllers_={};}
        }else if(map_area_index_==1){
            const auto a1=st06_area1_update_80100924(st06_area_state_,[&](uint16_t f){return story_flag(f);});
            if(a1.flag_set)set_story_flag(*a1.flag_set,true);
            if(a1.start_event11&&st06_event_profile_){st03_event8_=start_st03_s6_event(11);st06_talker_.reset();}
        }
    }
    if(stage_==9){
        // 0x801005F4 at the end of the area setup: 0x16 on every area load.
        if(loaded_now){set_story_flag(0x16,true);st09_area0_state_=0;}
        // The per-frame dispatcher 0x8010061C runs once the loader is done:
        // from the frame after the load (CANDIDATE timing; the load frame's
        // object reset would drop a set spawned on it, run57).
        else if(map_area_index_==0){
            const auto a0=st09_area0_update_80100670(st09_area0_state_,[&](uint16_t f){return story_flag(f);});
            if(a0.object_set){st03_area1_object_set_=*a0.object_set;spawn_st03_object_set(*a0.object_set);}
            // 0x8001DDE4(0x17): the rescue (one scene, +4 = 0).
            if(a0.event_unported&&st03_event8_profile_&&st03_event8_profile_->st09_rescue_loaded&&!st03_event8_.active){
                st03_event8_=start_st03_event8(0);st03_event8_.event=0x17;
            }
        }
    }
    if(stage_==0x0C&&!loaded_now&&!story_flag(0x1FF))
        (void)st0c_area0_enter_801012d4(0,[&](uint16_t f){return story_flag(f);},[&](uint16_t f,bool v){set_story_flag(f,v);});   // block +4 = 0 (CANDIDATE)
    if(stage_==0x0C&&story_flag(0x1FF)&&map_area_index_==0){
        if(st0c_area0_update_80100ed4(st0c_area0_state_)){
            spawn_st03_object_set(0);   // the ruin guard (0x8010CB70)
            // 0x80100F14..0x80100F38: 0x8003AC9C(0x80048C60(0xB00, 0, 0x900), 0x000E0100) puts the
            // variant-1 descriptor (floor only: the gate walls of variant 0 drop out) on that IDX row.
            // Oracle: row 413 0x801952C0 -> 0x801952F0 at 0x8003ACD4 on the first frame after load.
            if(const auto c=runtime_map_find_cell(*map_,map_area_index_,0xB00,0x900);c&&c->packed_cell>0)
                if(const auto d=source_descriptor_by_word0_8003ac24(*map_,0x000E0100u))
                    write_idx_descriptor(uint16_t(c->packed_cell),*d);
        }
    }else if(stage_!=0x0C||loaded_now)st0c_area0_state_=0;
    // An area load frees the outgoing area's ST03 objects (0x80103BA0 path).
    if(loaded_now)release_st03_objects();
    const bool entered=stage_==3&&story_flag(0x1FF);
    if(entered&&map_area_index_==2){
        // Area 2's set-up 0x80100BF8: the first pass, then states 3..5 (S6).
        const auto flag=[&](uint16_t f){return story_flag(f);};
        if(st03_area2_setup_state_>=3&&st03_area2_setup_state_<=5){
            const auto late=st03_area2_late_step(st03_area2_setup_state_,flag);
            if(late.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*late.message});}catch(const std::exception&){}
            if(late.release_set)release_st03_objects();
            if(late.object_set){st03_area1_object_set_=*late.object_set;spawn_st03_object_set(*late.object_set);}
            if(late.release_slot0&&st03_objects_[0].w.live){st03_objects_[0]={};st03_s6_actors_[0].reset();st03_object_current_[0]=nullptr;}   // 0x80031824
            if(late.flag_set)set_story_flag(*late.flag_set,true);
            if(late.start_event&&st03_s6_profile_)st03_event8_=start_st03_s6_event(*late.start_event);
        }else if(st03_area2_setup_state_==2){
            // S9: 0x80100DD0 (flag 6 -> 255; 0x604 -> clear it, event 8 scene 4).
            const auto s2=st03_area2_state2_80100dd0(st03_area2_setup_state_,flag);
            if(s2.event8_scene&&!st03_event8_.active&&st03_event8_profile_){
                if(s2.clear_604)set_story_flag(0x604,false);
                st03_event8_=start_st03_event8(*s2.event8_scene);
            }
        }else{
            const auto a2=st03_area2_setup_step(st03_area2_setup_state_,flag);
            if(a2.object_set){st03_area1_object_set_=*a2.object_set;spawn_st03_object_set(*a2.object_set);}
            if(a2.flag_set)set_story_flag(*a2.flag_set,true);
            if(a2.event8_scene&&st03_event8_profile_)st03_event8_=start_st03_event8(*a2.event8_scene);
            // Flag 12 with 0x22 and not 0x45: 0x80103CC4(0), then 0x8001EAE8(0x80116754): Roll at the car.
            if(a2.respawn_slot0_unported&&st03_s6_profile_&&st03_s6_profile_->roll_car){
                st03_objects_[0]={};st03_s6_actors_[0].reset();st03_object_current_[0]=nullptr;
                spawn_st03_record(*st03_s6_profile_->roll_car);
            }
        }
    }else st03_area2_setup_state_=0;
    if(entered&&map_area_index_==1){
        // ST03 area 1 set-up 0x80100990 every frame (its byte +4 restarts at
        // 0 on each area-1 entry: CANDIDATE).
        st03_area1_setup_done_=true;
        const auto setup=st03_area1_setup_step(st03_area1_setup_state_,[&](uint16_t f){return story_flag(f);},
            rds16w(player_,0x14),rds16w(player_,0x18));
        if(setup.object_set){st03_area1_object_set_=*setup.object_set;spawn_st03_object_set(*setup.object_set);}
        if(setup.flag_set)set_story_flag(*setup.flag_set,true);
        if(setup.flag_clear)set_story_flag(*setup.flag_clear,false);
        if(setup.event8_scene&&st03_event8_profile_)st03_event8_=start_st03_event8(*setup.event8_scene);
    }else{st03_area1_setup_done_=false;st03_area1_setup_state_=0;}
    if(stage_!=3&&stage_!=5&&stage_!=6&&stage_!=9)return;
    auto& ev=st03_event8_;
    if(stage_==3&&ev.active&&(ev.event==0x60||ev.event==0x61)){update_st03_s6_event(in);return;}
    if(stage_==5&&ev.active&&ev.event==0x0C){update_st05_event12(in);return;}
    if(stage_==5&&ev.active&&ev.event==5){update_st05_event5(in);return;}
    if(stage_==5&&ev.active&&ev.event==14){update_st05_event14(in);return;}
    if(stage_==5&&st05_event6_.ev.active){update_st05_event6(in);return;}
    if(stage_==6&&ev.active&&(ev.event==13||ev.event==11||ev.event==98)){update_st06_event(in);return;}
    if(!ev.active||!st03_event8_profile_)return;
    St03Event8Step step;
    if(stage_==9){
        St09Event17Inputs e;
        if(ev.state==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
        e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
        e.flag_60d=story_flag(0x60D);e.flag_12=story_flag(12);
        if(!st03_objects_.empty()&&st03_objects_[0].w.live){
            // 0x80031BEC(player +0x14, man +0x14, +0x442, 32).
            const auto& m=st03_objects_[0].w.raw_14;
            const auto h=source_heading_80031198(rds16w(player_,0x14),rds16w(player_,0x18),m[0],m[2],actor_angle_steps_);
            e.turn_delta=h?class20_03_turn_step(uint16_t(*h),rd16w(player_,0x442),32):0;
        }
        step=step_st09_event17_80100788(ev,*st03_event8_profile_,e);
    }else{
    St03Event8Inputs input;
    if((ev.scene==0&&ev.state==1)||(ev.scene==1&&ev.state<=1)||(ev.scene==2&&ev.state==2)||(ev.scene==3&&ev.state==0)||(ev.scene==4&&ev.state==2)){   // 0x80042238 runs only in the state that calls it
        const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);
        input.player_ready=ready&&*ready;
    }
    // CANDIDATE: the main-loop subphase 0x800C1B11 reads 2 once the arrival
    // fade is over; the port has no loader subphases after a stage load.
    input.subphase_2=!source_fade_callback_.running&&!source_fade_intents_.count;
    // The slot-0 window flag: open while a dialogue runs (area 1's bank is
    // st03_00.msg, the runtime's bank for area index 1).
    input.message_open=dialogue_.active;
    input.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    if(ev.scene==1&&ev.state==2){
        // CANDIDATE: 0x80048E6C(player) as the port's floor query under the pose.
        input.player_on_floor=player_contact_.floor_y&&*player_contact_.floor_y==rds16w(player_,0x16);
        // 0x80031BEC(+0x14, (-2240, 7000) from 0x801164DC, +0x56, 32).
        const auto target=source_heading_80031198(rds16w(player_,0x14),rds16w(player_,0x18),-2240,7000,actor_angle_steps_);
        input.turn_delta=target?class20_03_turn_step(uint16_t(*target),rd16w(player_,0x56),32):0;
    }
    if(ev.scene==2){
        input.camera_busy=source_camera_busy_8003a13c(source_gameplay_camera_);   // 0x8003A13C
        input.flag_606=story_flag(0x606);
        if(st03_objects_.size()>1&&st03_objects_[1].w.live){
            input.barrell=st03_objects_[1].w.raw_14;
            const auto h=source_heading_80031198(input.barrell[0],input.barrell[2],rds16w(player_,0x14),rds16w(player_,0x18),actor_angle_steps_);
            input.heading_barrell_to_player=h?uint16_t(*h):0;
        }
    }
    if(ev.scene==3||ev.scene==4){   // S9
        input.flag_22=story_flag(22);input.flag_607=story_flag(0x607);
        input.camera_busy=source_camera_busy_8003a13c(source_gameplay_camera_);
        if(!st03_objects_.empty()&&st03_objects_[0].w.live){
            input.roll=st03_objects_[0].w.raw_14;
            const auto h=source_heading_80031198(input.roll[0],input.roll[2],rds16w(player_,0x14),rds16w(player_,0x18),actor_angle_steps_);
            input.heading_roll_to_player=h?uint16_t(*h):0;
            // 0x80031BEC(player +0x438, Roll +0x14, +0x442, 32 / 80): from the walk target, not the pose.
            const auto t=source_heading_80031198(rds16w(player_,0x438),rds16w(player_,0x43C),input.roll[0],input.roll[2],actor_angle_steps_);
            input.turn_to_roll=t?class20_03_turn_step(uint16_t(*t),rd16w(player_,0x442),ev.scene==3?32:80):0;
        }
    }
    step=step_st03_event8(ev,*st03_event8_profile_,input);
    }
    if(step.player){
        // The event writes player state 3/1's targets (+0x428 16.16, +0x438
        // shorts via 0x80030150, heading +0x442); player state 3
        // (0x80041B8C) copies them into the pose every frame. The oracle
        // shows no walk: state 3/2 with the pose at the target two frames
        // after event 8 starts (VERIFIED_1TO1, m3_00 run).
        const auto& p=*step.player;
        if(p.from_pose){
            // Scene 1 state 0: +8 = 3, +9 = 1, +0xBD |= 0x10, targets = pose.
            player_.bytes[8]=3;player_.bytes[9]=1;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
            for(size_t k=0;k<8;++k){player_.bytes[0x438+k]=player_.bytes[0x14+k];player_.bytes[0x440+k]=player_.bytes[0x54+k];}
            for(size_t k=0;k<16;++k)player_.bytes[0x428+k]=player_.bytes[0x1C+k];
        }else{
            for(size_t a=0;a<3;++a){
                wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(p.position[a]))<<16));
                wr16w(player_,0x438+a*2,uint16_t(p.position[a]));
            }
            if(p.walk){
                player_.bytes[8]=3;player_.bytes[9]=1;
                wr16w(player_,0x440,0);wr16w(player_,0x442,0);wr16w(player_,0x444,0);
                player_.bytes[0x448]=48;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
            }
        }
        if(p.heading)wr16w(player_,0x442,*p.heading);
    }
    if(step.player_anim_448)player_.bytes[0x448]=*step.player_anim_448;
    if(step.player_heading_add)wr16w(player_,0x442,uint16_t((rd16w(player_,0x442)+uint16_t(*step.player_heading_add))&0xFFFu));
    if(step.player_heading_zero)wr16w(player_,0x442,0);
    if(step.player_heading_442)wr16w(player_,0x442,*step.player_heading_442);
    if(step.player_heading_56)wr16w(player_,0x56,*step.player_heading_56);
    // Player +0 bit 1 (drawn) with +0xBD bit 0x40 (CANDIDATE: the port's
    // player draw does not read +0 yet).
    if(step.camera_focus){   // 0x80039FFC(point, distance, yaw, 0x800A396C + 0x61)
        const auto& f=*step.camera_focus;
        source_camera_focus_80039ffc(source_gameplay_camera_,{f.point[0],f.point[1],f.point[2]},f.distance,f.yaw,
            source_gameplay_camera_.pitch_800a396c+f.a3_add);
        player_.bytes[0x44D]=0;   // 0x800B55FD
    }
    if(step.camera_restore_80039e50){source_camera_return_80039e50(source_gameplay_camera_,player_);player_.bytes[0x44D]=0;}
    if(step.player_hide){player_.bytes[0]=uint8_t(player_.bytes[0]&~2u);player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x40u);}
    if(step.player_show){player_.bytes[0]=uint8_t(player_.bytes[0]|2u);player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]&~0x40u);}
    for(uint8_t f=0;f<step.flag_clear_count;++f)set_story_flag(step.flag_clears[f],false);
    if(step.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*step.sound_8001a008,0,0);
    for(uint8_t m=0;m<step.message_count;++m){
        // 0x80053A08(0, n): opens block n of the area's bank; an absent bank
        // or block opens nothing (and the scene's waits pass).
        if(dialogue_.active)break;   // 0x8005382C refuses while slot 0 runs
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),step.messages[m]});}
        catch(const std::exception&){}
    }
    if(step.skipped&&dialogue_.active)stop_dialogue();   // 0x80053A30 closes the windows
    if(step.flag_set)set_story_flag(*step.flag_set,true);
    for(uint8_t f=0;f<step.more_flag_count;++f)set_story_flag(step.more_flags[f],true);
    if(step.sound_at_player)queue_object_sound(*step.sound_at_player,{{rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)}});   // 0x8001A050(n, player +0x14)
    // step.player_8002ff34 (0x8002FF34(player, 512, 0, 0)) is not applied (CANDIDATE: its effect is untraced).
    if(step.player_release)source_player_event_release_80042314(player_);
    if(step.release_set)release_st03_objects();   // 0x80103BA0 (ST09: 0x80100BF0, set 0's objects)
    if(step.spawn_set){st03_area1_object_set_=*step.spawn_set;spawn_st03_object_set(*step.spawn_set);}
    // Scene-object writes (*(0x8011CB30 + 4 * i)), after a respawn in the
    // same tick (scene 2 state 2 respawns set 1, then writes +4 / +8).
    for(size_t i=0;i<step.objects.size()&&i<st03_objects_.size();++i){
        auto& o=st03_objects_[i];const auto& wr=step.objects[i];
        if(!o.w.live)continue;
        if(wr.variant_04)st03_object_set_variant(o,*wr.variant_04,st03_event8_profile_&&st03_event8_profile_->generic_classes?&*st03_event8_profile_->generic_classes:nullptr);   // +4: the class row's column
        if(wr.state_08)o.w.state_08=*wr.state_08;
        if(wr.state_09){o.w.state_09=*wr.state_09;o.w.sub_0a=0;
            if(st09_trapped_[i]){st09_trapped_[i]->action_09=*wr.state_09;st09_trapped_[i]->phase_0a=0;}}
        if(wr.clear_0a_0b){o.w.sub_0a=0;o.w.byte_0b=0;}
        if(wr.heading_56)o.w.rot_54[1]=*wr.heading_56;
        auto id_of=[&](uint8_t k)->uint8_t{return k<st03_objects_.size()?uint8_t(st03_objects_[k].family|k):0;};
        if(wr.byte_0c_from)o.w.byte_0c=id_of(*wr.byte_0c_from);
        if(wr.byte_0d_from)o.w.byte_0d=id_of(*wr.byte_0d_from);
        if(wr.byte_0f_or)o.byte_0f=uint8_t(o.byte_0f|*wr.byte_0f_or);
        if(wr.clear_0b)o.w.byte_0b=0;
    }
    if(step.release_slots)for(size_t i=0;i<st03_objects_.size();++i)if(step.release_slots&(1u<<i)){st03_objects_[i]={};st03_object_current_[i]=nullptr;}   // 0x80103CC4(i)
    if(step.ended)set_story_flag(uint16_t(0x380u+ev.event),true);   // 0x8001D9F0: 0x380 + event
    if(step.unsupported_scene&&ev.active)ev.active=false;   // scenes 3..4 (or missing data): no hang
    st03_event8_step_=step;
}
bool RuntimeSession::bind_source_post_win_profile(SourcePostWinProfile profile) noexcept {
    if(!profile.loaded||(profile.event!=3&&profile.event!=2&&profile.event!=4))return false;
    const size_t i=profile.event==3?0:profile.event==2?1:2;
    source_post_win_profiles_[i]=std::move(profile);
    return true;
}
void RuntimeSession::update_source_post_win_event(const RuntimeInputFrame& in){
    source_post_win_step_={};
    auto& ev=source_post_win_;
    // An event area cut (356C = 0xFF) sends the main phase to the load
    // subphase (0x800163DC), so the event does not tick until the loader ran.
    if(ev.active&&source_post_win_handoff_)return;
    if(!ev.active){
        // A retained hand-off waits for its loader (event 3) or for a stage
        // the port does not load (event 2).
        if(source_post_win_handoff_)return;
        if(stage_==2){
            // ST02 poll 0x80100238: on the first visit (byte 0x800989FC == 0,
            // CANDIDATE for a fresh game) 0x80100204 sets 0x600 and counts the
            // visit; table 0x80106C28 then starts event 4 from flag 0x600.
            if(!source_stage_visit_800989fc_){set_story_flag(0x600,true);source_stage_visit_800989fc_=1;}
            if(!story_flag(0x600)||!source_post_win_profiles_[2])return;
            ev=start_source_post_win_event(4);
            source_post_win_cd_.reset();source_post_win_cd_done_=false;
        }
        else if(!source_event_profile_||source_event_stage_!=0)return;
        if(!ev.active&&(source_door_event0_.active||source_door_request_))return;
        if(!ev.active&&source_event_work_&&source_event_work_->known[0]&&source_event_work_->active00())return;
        // The ST00 poll 0x80100598 over the bound table, as the pipeline runs
        // it: the first set flag wins. The pipeline cannot poll after a door
        // transition (356C is unknown there), so the native events take the
        // poll's result here; only events 3 and 2 are started.
        std::optional<uint8_t> selected;
        if(!ev.active)for(const auto& r:source_event_profile_->records)
            if(story_flag(r.flag)){selected=r.event;break;}
        if(!ev.active&&(!selected||(*selected!=3&&*selected!=2)||!source_post_win_profiles_[*selected==3?0:1]))return;
        // 0x8001DDE4: work zeroed, +0 = 1, +1 = event (HP is never negative here).
        if(!ev.active)ev=start_source_post_win_event(*selected);
        source_post_win_cd_.reset();source_post_win_cd_done_=false;
        if(source_event_work_&&selected){
            auto& w=*source_event_work_;
            w.raw[0]=1;w.raw[1]=*selected;w.raw[4]=0;w.known[0]=w.known[1]=w.known[4]=1;
        }
    }
    const auto& profile=*source_post_win_profiles_[ev.event==3?0:ev.event==2?1:2];
    SourcePostWinInputs input;
    // 0x80042238 has player stores, so it runs only in the phase that calls it.
    if(((ev.event==3||ev.event==4)&&ev.phase==0)||(ev.event==2&&ev.phase==1)){
        const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);
        input.player_ready=ready&&*ready;
    }
    input.cd_done=source_post_win_cd_done_;
    const auto& fw=source_fade_context_.work_80098a68;
    // CANDIDATE: with no fade running or queued in the native scheduler,
    // 0x80098A72 reads 0 (it is only raised while a fade runs).
    input.fade_busy=(fw.known[10]&&fw.known[11])?uint16_t(fw.raw[10]|(uint16_t(fw.raw[11])<<8))
        :(source_fade_callback_.running||source_fade_intents_.count?uint16_t(1):uint16_t(0));
    input.start_skip=(in.pressed_psx_mask&0x0008u)!=0;   // 0x8001DE84 (Start, CANDIDATE bit)
    auto step=step_source_post_win_event(ev,profile,input);
    if(step.cd_request){source_post_win_cd_=step.cd_request;source_post_win_cd_done_=false;}
    if(step.player_hidden)player_.bytes[0]=uint8_t(player_.bytes[0]&0xFCu);
    if(step.fade_type){
        auto& f=source_fade_context_.work_80098a68;
        if(!f.known[10]||!f.known[11]){f.raw[10]=f.raw[11]=0;f.known[10]=f.known[11]=1;}  // same CANDIDATE as above
        (void)consume_source_fade_startup_80017c30_mode0(source_fade_context_,
            source_fade_profile_?&*source_fade_profile_:nullptr,&source_fade_intents_,step.fade_type);
    }
    if(step.handoff){
        set_story_flag(step.handoff->cleared_flag,false);           // 0x8001DCD0
        if(ev.event==4)set_story_flag(0,false);                          // 0x8001DCD0(0)
        if(ev.event==3||ev.event==4)player_.bytes[0]=uint8_t(player_.bytes[0]|1u);  // 0x800B51B0 |= 1
        source_player_event_release_80042314(player_);
        if(source_event_work_)source_event_work_->raw[0]=0;
        // 0x8001D9F0: event +0 went to 0 in its handler, so the dispatcher
        // sets flag 0x380 + event id (oracle: 0x384 with 0x600's clear).
        set_story_flag(uint16_t(0x380+ev.event),true);
        source_post_win_handoff_=step.handoff;++source_post_win_generation_;
    }else if(step.area_cut&&*step.area_cut!=map_area_index_&&registered_area(*step.area_cut)){
        // 0x801002C8. A cut to the current area reloads it in the original;
        // the port keeps it (ST02's areas own no objects; CANDIDATE).
        source_post_win_handoff_=source_st02_event_area_cut(*step.area_cut);++source_post_win_generation_;
    }
    if(ev.event==4)update_source_st02_event4_actors(profile);
    source_post_win_step_=step;
}
void RuntimeSession::update_source_st02_event4_actors(const SourcePostWinProfile& profile){
    // The object update (0x8001E070) for event 4's spawned slots. CANDIDATE
    // order: after the event handler in the same frame, slots 0..4 in turn;
    // 1F800002 is taken from the frame counter (CANDIDATE phase). Models and
    // pose banks come from the stage EBD (one ST02_01.EBD for every area),
    // decoded once when the first slot spawns, within 768 KB; a class-40 slot
    // without a bank reports SequenceUnavailable and waits, any slot without
    // a model is simply not drawn.
    auto& ev=source_post_win_;
    if(!source_st02_banks_tried_&&(ev.slots[0].spawned||ev.slots[1].spawned||ev.slots[2].spawned||
                                   ev.slots[3].spawned||ev.slots[4].spawned)){
        source_st02_banks_tried_=true;
        size_t budget=768u*1024u;
        const auto take=[&](uint8_t cls,uint8_t sub,uint8_t variant){
            auto m=decode_st02_event4_actor_model(area_.ebd,cls,sub,variant,budget);
            budget-=std::min(budget,m.decoded_bytes);return m;
        };
        for(const auto& r:profile.spawns){
            if(r[0]>4)continue;
            if(r[0]==4){source_st02_prop_models_[0]=take(r[3],r[1],0);source_st02_prop_models_[1]=take(r[3],r[1],1);continue;}
            source_st02_models_[r[0]]=take(r[3],r[1],0);
            source_st02_sequence_.banks[r[0]]=source_st02_models_[r[0]].bank;
        }
    }
    St02ActorContext ctx;
    ctx.refs=reference_tables_?&*reference_tables_:nullptr;ctx.frame_1f800002=uint16_t(frame_counter_);
    ctx.roll_801079e4=profile.st02_prop_roll.empty()?nullptr:&profile.st02_prop_roll;
    ctx.sequence=&source_st02_sequence_;
    for(size_t i=0;i<source_st02_actors_.size();++i){
        auto& w=source_st02_actors_[i];auto& tick=source_st02_actor_ticks_[i];tick={};
        if(!ev.slots[i].spawned){w={};continue;}
        if(!w.live&&!w.released)for(const auto& r:profile.spawns)if(r[0]==i){w=spawn_st02_event4_actor(r);break;}
        if(!w.live)continue;
        apply_st02_event4_slot_writes(w,ev.slots[i]);
        ctx.prop=i==1?&source_st02_actors_[4]:nullptr;
        tick=step_st02_event4_actor(w,ctx);
        if(i<3)continue;   // class 40 drove its own sequence
        // Class 20: 0x8002F9C4 (20/27: variant +0x0C picks the row), request 0
        // through 0x800322A8, then 0x80032538 steps with 0x80032488's rules.
        if(i==4&&tick.model_init){
            source_st02_models_[4]=source_st02_prop_models_[tick.model_variant&&*tick.model_variant?1:0];
            source_st02_sequence_.banks[4]=source_st02_models_[4].bank;
        }
        auto& seq=source_st02_sequence_;
        if(tick.pose_restart)seq.restart(uint8_t(i),0);
        for(uint8_t s=0;s<tick.sequence_steps;++s)seq.advance(uint8_t(i));
    }
}
void RuntimeSession::release_st03_objects() noexcept {
    for(auto& o:st03_objects_)o={};
    st03_object_current_.fill(nullptr);st03_object_ticks_={};st09_trapped_={};st09_trapped_ticks_={};st03_s6_actors_={};st04_kids_={};st05_actors_={};st06_guards_={};st06_chasers_={};
    st05_pole_trons_={};st05_dogs_={};st03_roll_v2_={};st04_roll_v1_={};st05_roll_v3_={};st05_tanks_={};st05_tank_hit_targets_={};st05_tank_proxy_requests_.clear();st05_riders_={};st05_key_.reset();st05_key_pass_={};st05_shooter_=0;st05_bullets_.clear();st05_tron_slot_.reset();st05_dog_slot_.reset();st05_event_busy_=false;
    st05_mech_.reset();st05_mech_slot_.reset();st05_mech_hit_targets_={};st05_mech_proxy_requests_.clear();st05_mech_shots_.clear();
    st05_rider_models_={}; st05_hop_model_={}; st05_key_model_={}; st05_key_rest_={};
}
void RuntimeSession::spawn_st03_object_set(uint8_t n){
    // 0x80103AB0(n): 0x8001EAE8 for each record of set n into its slot.
    if(!st03_event8_profile_||n>=st03_event8_profile_->object_sets.size())return;
    for(const auto& r:st03_event8_profile_->object_sets[n])spawn_st03_record(r);
}
void RuntimeSession::load_st05_companions(size_t& budget, uint8_t variant) {
    auto& rider=st05_rider_models_[variant];
    if (!rider.mesh) {
        rider=decode_st03_npc_model(area_.ebd,0x1a,budget,{2,10},0x20,variant);
        budget-=std::min(budget,rider.decoded_bytes);
    }
    if (!st05_hop_model_.mesh) {
        st05_hop_model_=decode_st03_npc_model(area_.ebd,0,budget,{0x30,0x11});
        budget-=std::min(budget,st05_hop_model_.decoded_bytes);
    }
    // m3_30: *0x80138094 is family 60, kind 0D. One rigid part, no bank.
    if (st05_key_model_.mesh) return;
    try {
        const auto rows=find_ebd_entries(area_.ebd,0x60,0x0d);
        if (rows.empty()) return;
        auto mesh=decode_ebd_class60_mesh(area_.ebd,rows.front(),ActorMeshTier::NEAR,budget);
        st05_key_rest_.base_translation.resize(mesh.bindings.size());
        st05_key_model_.mesh=std::make_shared<const ActorMeshResource>(std::move(mesh));
        st05_key_model_.decoded_bytes=st05_key_model_.mesh->footprint.decoded_bytes;
        budget-=std::min(budget,st05_key_model_.decoded_bytes);
    } catch (const std::exception&) { st05_key_model_={}; }
}

void RuntimeSession::RiderAnim::tick(const St02ActorModel& model,uint8_t next) {
    if (!model.bank) return;
    const auto* anim=find_actor_animation_request(*model.bank,next);
    if (!anim) return;
    const auto& records=anim->sequence.records;
    if (request!=next) {
        if (actor_sequence_reset(cursor,records.data(),records.size())==ActorSequenceStatus::SourceBackedPartial)
            request=next;
    } else {
        (void)actor_sequence_step(cursor,records.data(),records.size());
    }
}
const ActorPoseResource* RuntimeSession::RiderAnim::pose(const St02ActorModel& model) const noexcept {
    return model.bank ? select_st02_event4_actor_pose(*model.bank,request,cursor) : nullptr;
}

void RuntimeSession::spawn_st03_record(const St03ObjectRecord& r,int index){
    // 0x8001EAE8 for one record into its slot (object sets and the S6 records).
    if(!st03_event8_profile_)return;
    size_t budget=1024u*1024u;
    for (const auto& rider:st05_rider_models_) budget-=std::min(budget,rider.decoded_bytes);
    budget-=std::min(budget,st05_hop_model_.decoded_bytes+st05_key_model_.decoded_bytes);
    for(const auto& m:st03_object_models_)budget-=std::min(budget,m.decoded_bytes);
    {
        const size_t slot=index>=0?size_t(index):size_t(r.slot);
        if(slot>=kSt03ObjectSlots)return;
        auto& m=st03_object_models_[slot];
        const bool same=m.mesh&&m.bank&&st03_model_class_[slot]==r.object_class;
        st03_objects_[slot]=spawn_st03_object(r,st03_event8_profile_->generic_classes?&*st03_event8_profile_->generic_classes:nullptr);
        st03_object_current_[slot]=nullptr;
        // ST09's trapped man: state 0 0x80107D28 (+0 |= 2 visible, request 20).
        const bool trapped=stage_==9&&r.family==0x20&&r.object_class==0x13&&r.subtype==1;
        st09_trapped_[slot].reset();st09_trapped_ticks_[slot]={};
        // S6: Roll at the car (5 v6), Roll and the officer of event 0x61 (5 v7, 0x24 v5).
        st03_s6_actors_[slot].reset();st04_kids_[slot].reset();st05_actors_[slot].reset();st06_guards_[slot].reset();st06_chasers_[slot].reset();st05_pole_trons_[slot].reset();st05_dogs_[slot].reset();st03_roll_v2_[slot].reset();st04_roll_v1_[slot].reset();st05_roll_v3_[slot].reset();st05_tanks_[slot].reset();st05_riders_[slot].reset();st05_tank_hit_targets_[slot]={};
        if(stage_==5&&r.family==0x20&&r.object_class==0x1C&&st05_tank_data_){   // S10: 0x801137AC
            St05Tank tk;(void)init_st05_tank_801139ec(tk,r.byte_04,r.word_08[0],*st05_tank_data_);
            tk.life_6e=kSt05TankLife[tk.index_03<3?tk.index_03:0];
            st05_tanks_[slot]=tk;st03_objects_[slot].w.flags_00|=2u;st03_objects_[slot].w.rot_54[1]=tk.heading_56;
            // The tank bypasses generic NPC setup. m3_30, slots 2..4:
            // +0x158..15C = 512 on all axes. Zero collapses the hull to a point.
            st03_objects_[slot].w.word_158=0x02000200u;
            st03_objects_[slot].w.word_15c=0x200;
            // +0x31C of the tank's pool work (0x8009F108 + 0x3C0 * slot): distinct proxy identities per tank.
            st05_tank_hit_targets_[slot].source_address=0x8009F108u+uint32_t(slot)*0x3C0u+0x31Cu;
            // 0x80031418: the rider (class 0x1A, +3 = the tank's); index 2 also makes the key (0x80031518)
            // and gives rider[1] (0x801380A4) the key bit (+0x0F |= 0x40).
            if (tk.index_03>=st05_rider_models_.size()) { st05_tanks_[slot].reset(); return; }
            load_st05_companions(budget,tk.index_03);
            St05RiderRuntime rr;
            (void)init_st05_rider_80111cec(rr.r,tk.index_03,(r.word_08[3]&4)!=0);
            rr.r.no_throw=(r.byte_04&0x40)!=0;
            rr.pos=r.position; rr.floor_y=r.position[1];
            rr.r.heading=rr.tank_heading=tk.heading_56;
            rr.rider.tick(st05_rider_models_[tk.index_03],0);
            st05_riders_[slot]=rr;
            if(tk.index_03==2)st05_shooter_=2;   // 0x80111E84: 0x80138024 = 2
            if(tk.index_03==2){
                St05KeyRuntime key;key.pos=r.position;key.floor_y=r.position[1];key.live=true;st05_key_=key;
                for(size_t q=0;q<st05_tanks_.size();++q)if(st05_tanks_[q]&&st05_tanks_[q]->index_03==1&&st05_riders_[q])st05_riders_[q]->r.byte_0f|=0x40u;
            }
            if(tk.index_03==1&&st05_key_)st05_riders_[slot]->r.byte_0f|=0x40u;   // tank 1 spawned after tank 2
        }
        if(stage_==5&&r.family==0x20&&r.object_class==5&&r.subtype==3){st05_roll_v3_[slot]=St05RollV3{};st03_objects_[slot].w.flags_00|=2u;}   // S9: 0x8010FE10
        if(stage_==4&&r.family==0x20&&r.object_class==5&&r.subtype==1){st04_roll_v1_[slot]=St04RollV1{};st03_objects_[slot].w.flags_00|=2u;}   // S9: 0x80104B6C
        // S9: Roll class 5 v2 (0x8010A594) in ST03's sets 12..15; record byte 4 is her +3.
        if(stage_==3&&r.family==0x20&&r.object_class==5&&r.subtype==2){St03RollV2 rv;rv.variant_03=r.byte_04;st03_roll_v2_[slot]=rv;st03_objects_[slot].w.flags_00|=2u;}
        // S8a: event 0x0C's Tron (class 0x28 v1) and Servbots (class 0 v5).
        const bool st05_actor=stage_==5&&r.family==0x20&&((r.object_class==0x28&&r.subtype==1)||(r.object_class==0&&r.subtype==5));
        if(st05_actor){st05_actors_[slot]=make_st05_actor(r.object_class==0x28?St05ActorKind::Tron:St05ActorKind::Servbot,r.byte_04);
            st03_objects_[slot].w.flags_00|=2u;}
        if(stage_==3&&r.family==0x20){
            if(r.object_class==5&&r.subtype==6)st03_s6_actors_[slot]=make_st03_s6_actor(St03S6Kind::RollCar);
            else if(r.object_class==5&&r.subtype==7)st03_s6_actors_[slot]=make_st03_s6_actor(St03S6Kind::RollCard);
            else if(r.object_class==0x24&&r.subtype==5)st03_s6_actors_[slot]=make_st03_s6_actor(St03S6Kind::OfficerCard);
        }
        if(trapped){St09TrappedMan man;man.message_0c=r.word_08[0];st09_trapped_[slot]=man;st03_objects_[slot].w.flags_00|=2u;
            st03_objects_[slot].check_box={{-32,32,-32,32,-32,32}};}   // +0x10 = 0x8011DF58 (+0x78 0x8011DF4C is the floor bounds)
        if(r.family==0x60){   // 0x8002F9C4 on the family-0x60 row: one-part static mesh (no banks)
            st03_static_pose_[slot].reset();
            budget+=m.decoded_bytes;m={};st03_model_class_[slot]=0xFF;
            try{
                const auto rows=find_ebd_entries(area_.ebd,0x60,r.object_class);
                if(!rows.empty()&&!area_.ebd.source_payload.empty()){
                    auto mesh=decode_ebd_class60_mesh(area_.ebd,rows[0],ActorMeshTier::NEAR,budget);
                    ActorPoseResource rest;rest.base_translation.assign(mesh.bindings.size(),{{0,0,0}});
                    m.decoded_bytes=mesh.footprint.decoded_bytes;budget-=std::min(budget,m.decoded_bytes);
                    m.mesh=std::make_shared<const ActorMeshResource>(std::move(mesh));
                    st03_static_pose_[slot]=std::move(rest);st03_model_class_[slot]=r.object_class;
                }
            }catch(const std::exception&){m={};}
            return;
        }
        st03_static_pose_[slot].reset();
        const bool pole_tron=stage_==5&&r.family==0x40&&r.object_class==9;   // S8d: 0x801016F0's Tron (family 0x40 row)
        const bool mech=stage_==5&&r.family==0x40&&r.object_class==0;          // S11: the mech (EBD 01c)
        if(mech){
            budget+=m.decoded_bytes;
            m=decode_st03_npc_model(area_.ebd,0,budget,{0,2,3,4,8,9,10,16,17,18,19,32,64,65,66,67},0x40);
            st03_model_class_[slot]=0xFF;budget-=std::min(budget,m.decoded_bytes);return;
        }
        if(r.family!=0x20&&!pole_tron){budget+=m.decoded_bytes;m={};st03_model_class_[slot]=0xFF;return;}
        if(pole_tron){
            budget+=m.decoded_bytes;m=decode_st03_npc_model(area_.ebd,9,budget,{2,3,4,5,6,7,8,9,10},0x40);
            st03_model_class_[slot]=0xFF;budget-=std::min(budget,m.decoded_bytes);return;
        }
        if (st05_tanks_[slot]) {
            budget+=m.decoded_bytes;
            m=decode_st03_npc_model(area_.ebd,0x1c,budget,{2,3,4,5,6,13},0x20,st05_tanks_[slot]->index_03);
            st03_model_class_[slot]=0xff;
            return;
        }
        if(!same){
            st03_model_class_[slot]=r.object_class;
            budget+=m.decoded_bytes;m=decode_st03_npc_model(area_.ebd,r.object_class,budget,
                trapped?std::vector<uint8_t>{20,21,2}:st05_actor?std::vector<uint8_t>{2,16,17,18,19,33}:
                (stage_==6&&(r.object_class==0x28||r.object_class==0x2A))?std::vector<uint8_t>{2}:
                (stage_==5&&r.object_class==0x2A)?std::vector<uint8_t>{16,17,18,19,20,21}:std::vector<uint8_t>{});
            budget-=std::min(budget,m.decoded_bytes);
        }
    }
}
void RuntimeSession::update_st03_objects(SourceRngService* rng){
    // The object update for the ST03 scene objects: slot order (CANDIDATE),
    // after the event in the same frame. 0x80048E6C is not run for them
    // (they keep the record's y; CANDIDATE). Rand: 0x8007FE50 is the BIOS A0 stub (t2 = 0xA0,
    // t1 = 0x2F, rand): seed = seed * 0x41C64E6D + 0x3039, result (seed >> 16) & 0x7FFF, the
    // step below (VERIFIED from the stub; the BIOS body is the standard A(2Fh)). The seed is
    // the BIOS's global one shared by every rand() caller: with the shared SourceRngService
    // admitted (its seed comes from the oracle-observed profile) the draws use it at their real
    // call sites; without it a local seed from 0 stands in (CANDIDATE). The EXE has no srand
    // stub (no A0:30 call), so nothing reseeds after boot.
    if(stage_!=3&&stage_!=4&&stage_!=5&&stage_!=6&&stage_!=9&&stage_!=0x0C)return;
    // The talk runner's block +0 clears once the talk's window closed.
    if(st03_talk_active_&&!dialogue_.active&&!save_screen_frames_&&!window_talk_open_)st03_talk_active_=false;
    st05_tank_proxy_requests_.clear();   // rebuilt by this frame's tank updates
    st05_mech_proxy_requests_.clear();
    // The mech's model is in EBD 01c, which main swaps in after the tick that ended event 6: wait for its
    // rows (family 0x40 class 0) so the model and animations decode (30 frames at most, then without).
    if(stage_==5&&st05_mech_pending_&&(!find_ebd_entries(area_.ebd,0x40,0).empty()||++st05_mech_wait_>=30)){
        st05_mech_pending_=false;st05_mech_wait_=0;spawn_st05_mech();
    }
    struct RidersAfter{RuntimeSession* s;~RidersAfter(){if(s->stage_==5)s->update_st05_riders_and_key();}} riders_after{this};
    for(size_t i=0;i<st03_objects_.size();++i){
        auto& o=st03_objects_[i];auto& t=st03_object_ticks_[i];t={};
        if(o.w.live&&st09_trapped_[i]){update_st09_trapped_man(i);continue;}
        if(o.w.live&&st03_s6_actors_[i]){update_st03_s6_actor(i);continue;}
        if(o.w.live&&st04_kids_[i]){update_st04_kid(i);continue;}
        if(o.w.live&&st05_actors_[i]){update_st05_actor(i);continue;}
        if(o.w.live&&st06_guards_[i]){update_st06_guard(i);continue;}
        if(o.w.live&&st06_chasers_[i]){update_st06_chaser(i);continue;}
        if(o.w.live&&st05_pole_trons_[i]){update_st05_pole_tron(i);continue;}
        if(o.w.live&&st05_dogs_[i]){update_st05_dog(i);continue;}
        if(o.w.live&&st03_roll_v2_[i]){update_st03_roll_v2(i);continue;}
        if(o.w.live&&st04_roll_v1_[i]){update_st04_roll_v1(i);continue;}
        if(o.w.live&&st05_roll_v3_[i]){update_st05_roll_v3(i);continue;}
        if(o.w.live&&st05_mech_&&st05_mech_slot_&&*st05_mech_slot_==i){update_st05_mech(i);continue;}
        if(o.w.live&&st05_tanks_[i]){update_st05_tank(i);continue;}
        if(!o.w.live||!(o.generic||o.scene_v1||o.car))continue;
        St03NpcInputs in;
        in.player_x=rds16w(player_,0x14);in.player_z=rds16w(player_,0x18);
        in.idle_timers=st03_event8_profile_&&st03_event8_profile_->idle_timers_loaded?&st03_event8_profile_->idle_timers:nullptr;
        // With the shared service (the BIOS's one global seed) the draws come from its seed and are
        // staged and committed after the step at the sites the step reports; without it a local seed.
        const bool shared=rng&&rng->admitted();
        const uint32_t next=(shared?rng->seed32():st03_npc_seed_)*1103515245u+12345u;
        in.rand=uint16_t((next>>16)&0x7fffu);
        const uint32_t next2=next*1103515245u+12345u;
        in.rand2=uint16_t((next2>>16)&0x7fffu);
        in.refs=reference_tables_?&*reference_tables_:nullptr;
        if(st03_event8_profile_&&st03_event8_profile_->walk_loaded){in.walk_speeds=&st03_event8_profile_->walk_speeds;in.walk_tables=&st03_event8_profile_->walk_tables;}
        in.animation_finished=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
        in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
        in.heading_to_player=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],rds16w(player_,0x14),rds16w(player_,0x18),actor_angle_steps_);
        in.window_open=dialogue_.active;   // 0x80098A58 & 0x00200000 (CANDIDATE: any open window)
        in.angle_steps=actor_angle_steps_;
        if(st03_event8_profile_&&st03_event8_profile_->car_paths_loaded)in.car_paths=&st03_event8_profile_->car_paths;
        in.flag4=story_flag(4);
        in.player_y=rds16w(player_,0x16);
        // 0x80036294(+0x0C / +0x0D): id 0 is the player; an ST03 object's id
        // (its +1) is family | slot here (CANDIDATE: the original's +1 is
        // its pool index; the scenes only copy one object's +1 into another).
        auto resolve=[&](uint8_t id)->std::optional<std::array<int16_t,3>>{
            if(id==0)return std::array<int16_t,3>{rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
            const size_t k=id&31u;
            if(k<st03_objects_.size()&&st03_objects_[k].w.live&&st03_objects_[k].family==(id&0xE0u))return st03_objects_[k].w.raw_14;
            return std::nullopt;
        };
        in.id_target=resolve(o.w.byte_0c);in.id_target2=resolve(o.w.byte_0d);
        in.talk_active=st03_talk_active_;in.save_phase=save_screen_frames_!=0;
        in.anim_a6=int8_t(st03_object_cursor_[i].opaque_a6);
        in.frame_1f800002=uint16_t(frame_counter_);   // CANDIDATE phase, as for event 4
        t=step_st03_npc(o,in);
        if(t.talk_target_taken||t.clear_player_target)player_check_npc_.reset();
        if(t.flag_set)set_story_flag(*t.flag_set,true);
        if(t.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*t.sound,0,0);
        if(t.reopen_menu){   // Data state 3: 0x80053A30(0) then 0x80053A08(0, 0xDC)
            st03_talk_active_=true;
            if(!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*t.reopen_menu});}
                catch(const std::exception&){}
        }
        if(t.talk_start){
            // 0x80063BC8 + the talk runner: message +0x0C in slot 0 of the
            // area's bank; player action 16 (talk pose) is not ported.
            st03_talk_active_=true;
            if(t.talk_window&&map_area_index_<message_banks_->size()){
                window_talk_request_=MessageRef{uint16_t(map_area_index_),*t.talk_start};window_talk_open_=true;
            }
            else if(!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*t.talk_start});}
                catch(const std::exception&){}
        }
        if(shared){
            if(t.rand_used){
                SourceRngUpdateTransaction rt;
                if(begin_source_rng_update(*rng,rt,{frame_counter_,frame_counter_,SourceRngUpdatePhase::St03ObjectCallback})==SourceRngStatus::Ready){
                    bool ok=stage_source_rng_st03(rt,{t.rand_ra,uint8_t(i)}).status==SourceRngStatus::Ready;
                    if(ok&&t.rand2_used)ok=stage_source_rng_st03(rt,{t.rand2_ra,uint8_t(i)}).status==SourceRngStatus::Ready;
                    if(ok)(void)commit_source_rng_update(*rng,rt);else{rollback_source_rng_update(rt);++st03_rng_rejected_;}
                }
            }
        }
        else if(t.rand2_used)st03_npc_seed_=next2;else if(t.rand_used)st03_npc_seed_=next;
        const auto& bank=st03_object_models_[i].bank;
        if(t.anim_request){
            st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
            if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
                st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
        }
        if(t.anim_advance&&st03_object_current_[i]){
            const auto& r=st03_object_current_[i]->sequence.records;
            if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
                st03_object_current_[i]=nullptr;
        }
    }
}
void RuntimeSession::update_st03_s6_event(const RuntimeInputFrame& in){
    // Events 0x60 (0x80104B80) and 0x61 (0x80104FF4); see source_st03_s6.h.
    auto& ev=st03_event8_;
    st03_event8_step_={};
    if(!st03_s6_profile_){ev.active=false;return;}
    const auto& p=*st03_s6_profile_;
    St03S6EventInputs e;
    if(ev.state==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
    e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    e.window_open=dialogue_.active;
    e.player={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
    e.player_heading=rd16w(player_,0x56);
    if(st03_objects_[0].w.live)e.slot0=st03_objects_[0].w.raw_14;
    if(st03_objects_[1].w.live)e.slot1=st03_objects_[1].w.raw_14;
    e.angle_steps=actor_angle_steps_;
    const uint8_t id=ev.event;
    auto st=id==0x60?step_st03_event60_80104b80(ev,p,e):step_st03_event61_80104ff4(ev,p,e);
    auto& step=st.base;
    if(st.player_state_30){player_.bytes[8]=3;player_.bytes[9]=0;player_.bytes[0x0C]=0;}   // 0x800B51B8 / B9 / BC
    if(step.player){
        // The scripts' state 0: targets +0x438 (+0x428 as 16.16), heading +0x442, +0x440 = +0x444 = 0.
        const auto& t=*step.player;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(t.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(t.position[a]));}
        if(t.heading)wr16w(player_,0x442,*t.heading);
        wr16w(player_,0x440,0);wr16w(player_,0x444,0);
    }
    if(step.player_anim_448)player_.bytes[0x448]=*step.player_anim_448;
    if(st.clear_player_talk)player_check_npc_.reset();   // player +0x184 = 0
    if(step.player_heading_add)wr16w(player_,0x442,uint16_t((rd16w(player_,0x442)+uint16_t(*step.player_heading_add))&0xFFFu));
    if(st.player_forward&&reference_tables_){
        // 0x8002FF34(player, n, 0, 0): +0x428 += the step along +0x56, then +0x438 (0x80030150).
        const auto d=reference_player_motion_delta(*reference_tables_,rd16w(player_,0x56),*st.player_forward,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t a=0;a<3;++a){
            const int32_t v=int32_t(uint32_t(rd32w(player_,0x428+a*4))+uint32_t(dv[a]));
            wr32w(player_,0x428+a*4,v);wr16w(player_,0x438+a*2,uint16_t(reference_fixed_to_short_80030150(v)));
        }
    }
    for(uint8_t m=0;m<step.message_count;++m){
        if(dialogue_.active)break;
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),step.messages[m]});}catch(const std::exception&){}
    }
    if(step.skipped&&dialogue_.active)stop_dialogue();
    if(st.spawn61){spawn_st03_record(p.spawns61[0]);spawn_st03_record(p.spawns61[1]);}
    if(st.release_slot1&&st03_objects_[1].w.live){st03_objects_[1]={};st03_s6_actors_[1].reset();st03_object_current_[1]=nullptr;}
    if(st.slot0_state08&&st03_s6_actors_[0])st03_s6_actors_[0]->state_08=*st.slot0_state08;
    if(step.flag_set)set_story_flag(*step.flag_set,true);
    if(step.player_release)source_player_event_release_80042314(player_);
    if(st.workshop)workshop_requested_=true;   // 0x800C1B91 = 1: main phase 5 from the next frame
    if(step.ended)set_story_flag(uint16_t(0x380u+id),true);   // 0x8001D9F0 (CANDIDATE for 0x60 / 0x61: oracle pending)
    if(step.unsupported_scene)ev.active=false;
    st03_event8_step_=step;
}
void RuntimeSession::update_st03_s6_actor(size_t i){
    auto& o=st03_objects_[i];auto& a=*st03_s6_actors_[i];auto& t=st03_object_ticks_[i];
    const auto& ev=st03_event8_;
    St03S6ActorInputs in;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.window_open=dialogue_.active;
    in.event_e9=ev.counters.e9;in.event_active=ev.active;
    in.flag_1a=story_flag(0x1A);
    in.self=o.w.raw_14;in.heading=o.w.rot_54[1];
    in.player={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
    if(st03_objects_[0].w.live)in.slot0=st03_objects_[0].w.raw_14;
    in.anim_a6=int8_t(st03_object_cursor_[i].opaque_a6);in.anim_a4=st03_object_cursor_[i].frame_a4;
    in.angle_steps=actor_angle_steps_;
    const auto k=step_st03_s6_actor(a,in);
    if(k.init)o.w.flags_00|=2u;   // +0 |= 2 (drawn); model 0x8002F9C4 is the slot's decoded model
    if(k.clear_player_target)player_check_npc_.reset();
    if(k.area_state)st03_area2_setup_state_=*k.area_state;   // 0x800989FC
    if(k.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*k.heading_add))&0xFFFu);
    if(k.walk&&reference_tables_){   // 0x8002FEA4(work, n, 0, 0)
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*k.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(k.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*k.sound,0,0);   // 0x8001A050 (positional; CANDIDATE: played flat)
    if(k.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*k.message});}catch(const std::exception&){}
    if(k.next_record&&st03_event8_.active)st03_event_next_record_8001f158(st03_event8_);
    if(k.released){o={};st03_s6_actors_[i].reset();st03_object_current_[i]=nullptr;return;}   // 0x80031824
    if(k.become_generic){   // Roll v7 state 8: +8..+0x0F = 0, +0x0C = 92, +4 = 0 (the generic NPC)
        st03_s6_actors_[i].reset();
        o.w.state_08=0;o.w.state_09=0;o.w.sub_0a=0;o.w.byte_0b=0;o.w.byte_0c=*k.become_generic;o.w.byte_0d=0;o.byte_0e=0;o.byte_0f=0;
        st03_object_set_variant(o,0,st03_event8_profile_&&st03_event8_profile_->generic_classes?&*st03_event8_profile_->generic_classes:nullptr);
    }
    t.checkable=true;   // 0x80051B68(work, 1, -1, 0) every tick
    if(k.anim_request)t.anim_request=k.anim_request;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st03_roll_v2(size_t i){
    // S9: Roll class 5 v2 (0x8010A594, source_st03_s9.h).
    auto& o=st03_objects_[i];auto& r=*st03_roll_v2_[i];auto& t=st03_object_ticks_[i];
    St03RollV2Inputs in;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.window_talking=dialogue_.active;   // CANDIDATE: 0x80098A58 & 0x00200000 read as "a window is open"
    in.anim_ended=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.anim_a6_1=st03_object_cursor_[i].opaque_a6==1;
    in.flag_609=story_flag(0x609);
    const auto turn_to=[&](int16_t x,int16_t z,int16_t step)->int16_t{   // 0x80031BEC(self, point, +0x56, step)
        const auto h=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],x,z,actor_angle_steps_);
        return h?class20_03_turn_step(uint16_t(*h),o.w.rot_54[1],step):0;
    };
    const int16_t px=rds16w(player_,0x14),pz=rds16w(player_,0x18);
    if(r.behaviour_09==3)in.turn_to_point=turn_to(kSt03RollTurnPoint[0],kSt03RollTurnPoint[2],64);
    if(r.behaviour_09==4){
        in.turn_to_point=turn_to(kSt03RollRunPoint[0],kSt03RollRunPoint[2],80);
        if(reference_tables_){   // the distance after this tick's walk (0x8002FEA4 then 0x8004B414; collision not applied)
            const auto d=reference_player_motion_delta(*reference_tables_,uint16_t((o.w.rot_54[1]+uint16_t(in.turn_to_point))&0xFFFu),320,0,0);
            const int32_t nx=reference_fixed_to_short_80030150(int32_t(uint32_t(o.w.fixed_1c[0])+uint32_t(d.dx_fixed)))-kSt03RollRunPoint[0];
            const int32_t nz=reference_fixed_to_short_80030150(int32_t(uint32_t(o.w.fixed_1c[2])+uint32_t(d.dz_fixed)))-kSt03RollRunPoint[2];
            in.dist2_run_point=nx*nx+nz*nz;
        }
    }
    if(r.behaviour_09==5){in.turn_to_player=turn_to(px,pz,int16_t(r.turn_step_64));in.turn_to_player_2048=turn_to(px,pz,2048);}
    const auto k=step_st03_roll_v2(r,in);
    if(k.clear_player_target)player_check_npc_.reset();
    if(k.flag_clear)set_story_flag(*k.flag_clear,false);
    if(k.flag_set)set_story_flag(*k.flag_set,true);
    if(k.heading_set)o.w.rot_54[1]=*k.heading_set;
    if(k.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*k.heading_add))&0xFFFu);
    if(k.walk&&reference_tables_){   // 0x8002FEA4(work, n, 0, 0)
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*k.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(k.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*k.sound_8001a008,0,0);   // 0x8001A008(267, 0, 0)
    t.checkable=k.talk_registered;   // 0x80051B68(work, 1, -1, 0)
    if(k.anim_request)t.anim_request=k.anim_request;   // the start frame (+3 = 2: 29) is not applied (CANDIDATE)
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& rr=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],rr.data(),rr.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st04_roll_v1(size_t i){
    // S9: ST04 Roll class 5 v1 (0x80104B6C, source_st03_s9.h).
    auto& o=st03_objects_[i];auto& r=*st04_roll_v1_[i];auto& t=st03_object_ticks_[i];
    St04RollV1Inputs in;
    in.anim_a6_1=st03_object_cursor_[i].opaque_a6==1;
    {const auto h=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],kSt04RollGate[0],kSt04RollGate[1],actor_angle_steps_);
     in.turn_to_gate=h?class20_03_turn_step(uint16_t(*h),o.w.rot_54[1],32):0;}
    if(reference_tables_){
        const int16_t speed=r.speed_44?r.speed_44:448;
        const auto d=reference_player_motion_delta(*reference_tables_,uint16_t((o.w.rot_54[1]+uint16_t(in.turn_to_gate))&0xFFFu),speed,0,0);
        const int32_t nx=reference_fixed_to_short_80030150(int32_t(uint32_t(o.w.fixed_1c[0])+uint32_t(d.dx_fixed)))-kSt04RollGate[0];
        const int32_t nz=reference_fixed_to_short_80030150(int32_t(uint32_t(o.w.fixed_1c[2])+uint32_t(d.dz_fixed)))-kSt04RollGate[1];
        in.dist2_gate=nx*nx+nz*nz;
    }
    const auto k=step_st04_roll_v1(r,in);
    if(k.flag_set)set_story_flag(*k.flag_set,true);
    if(k.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*k.heading_add))&0xFFFu);
    if(k.walk&&reference_tables_){
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*k.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(k.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*k.sound_8001a008,0,0);
    if(k.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*k.message});}catch(const std::exception&){}
    if(k.released){o={};st04_roll_v1_[i].reset();st03_object_current_[i]=nullptr;return;}   // 0x80031824
    t.checkable=true;   // 0x80051B68(work, 1, -1, 0x01000000)
    if(k.anim_request)t.anim_request=k.anim_request;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& rr=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],rr.data(),rr.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st03_workshop(){
    // Main phase 5 (0x80016160 -> r3_sup 0x801D816C), first visit only; the
    // phase's fades, file loads and the car interior are not shown (CANDIDATE:
    // the field stays on screen behind the window, the world is paused).
    St03WorkshopInputs in;in.flag_24=story_flag(0x24);in.window_open=dialogue_.active;
    const auto w=step_st03_workshop_801d816c(workshop_,in);
    if(w.flag_clear)set_story_flag(*w.flag_clear,false);
    if(w.open_block&&workshop_bank_&&!dialogue_.active)
        try{start_source_tutorial_dialogue({*workshop_bank_,*w.open_block});}catch(const std::exception&){}
    if(w.equip_weapon11){   // 0x800B5320..23 = 11, 1, 11, 1; 0x800B55FE / FF = 1 (special weapons are not ported)
        player_.bytes[0x170]=11;player_.bytes[0x171]=1;player_.bytes[0x172]=11;player_.bytes[0x173]=1;
        player_.bytes[0x44E]=1;player_.bytes[0x44F]=1;
    }
    if(w.unported_menu&&!workshop_bank_){workshop_.active=false;}   // no bank: leave at once
    if(w.unported_menu&&workshop_.state==1&&!dialogue_.active&&workshop_.sub!=0)workshop_.active=false;   // other visits: message 0 only
}
void RuntimeSession::update_st04_kid(size_t i){
    // S7: Jim 0x801061D8, Bensley 0x80105C08, Osh 0x80107990 (source_st04_s7.h).
    auto& o=st03_objects_[i];auto& k=*st04_kids_[i];auto& t=st03_object_ticks_[i];
    St04KidInputs in;
    in.self=o.w.raw_14;in.heading=o.w.rot_54[1];
    in.player={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
    in.player_heading=rd16w(player_,0x56);
    in.flag_60f=story_flag(0x60F);in.flag_610=story_flag(0x610);in.flag_32=story_flag(32);in.flag_618=story_flag(0x618);
    for(uint16_t f=0;f<7;++f)in.flag_611[f]=story_flag(uint16_t(0x611+f));
    in.talk_busy=st03_talk_active_;   // 0x800987B0 (the talk runner's block +0)
    in.window_open=dialogue_.active;
    in.camera_busy=source_camera_busy_8003a13c(source_gameplay_camera_);
    in.start_pressed=(st03_pressed_psx_mask_&0x0008u)!=0;   // 0x8001DE84
    in.anim_a4=st03_object_cursor_[i].frame_a4;
    in.angle_steps=actor_angle_steps_;
    const uint8_t state_before=k.state_08;
    const auto x=step_st04_kid(k,in);
    if(k.kind==St04KidKind::Jim&&x.camera_unported){
        if(state_before==20){
            // 0x8001E6C0(0,0,0), then the block: target +0x10.. (-3560,-200,3035),
            // yaw +0x40 = 0, pitch +0x44 = 384, distance +0x48 = 512.
            SourceCameraView v;v.target={{-3560,-200,3035}};v.yaw=0;v.pitch=384;v.distance=512;v.shift=0;
            stage_static_camera_=v;
        }else if(state_before==29)stage_static_camera_.reset();   // 0x800A395C = 1
    }
    if(x.init)o.w.flags_00|=2u;
    if(x.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*x.heading_add))&0xFFFu);
    for(uint8_t f=0;f<x.flag_set_count;++f)set_story_flag(x.flags_set[f],true);
    if(x.flag_clear)set_story_flag(*x.flag_clear,false);
    if(x.close_windows&&dialogue_.active)stop_dialogue();   // 0x80053AA4(0)
    if(x.player_target){
        const auto& p=*x.player_target;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(p[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(p[a]));}
        if(x.message)player_check_npc_.reset();   // +0x184 = 0
    }
    if(x.player_heading_add)wr16w(player_,0x442,uint16_t((rd16w(player_,0x442)+uint16_t(*x.player_heading_add))&0xFFFu));
    if(x.player_anim_448)player_.bytes[0x448]=*x.player_anim_448;
    if(x.player_hide){player_.bytes[0]=uint8_t(player_.bytes[0]&~2u);}
    if(x.player_show){player_.bytes[0]=uint8_t(player_.bytes[0]|2u);}
    if(x.player_release)source_player_event_release_80042314(player_);
    if(x.walk&&reference_tables_){   // 0x8002FEA4(work, +0x44, 0, 0)
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*x.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(x.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound,0,0);   // 0x8001A050 (CANDIDATE: flat)
    const auto open=[&](uint8_t b){if(!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),b});}catch(const std::exception&){}};
    if(x.talk){st03_talk_active_=true;open(*x.talk);}   // 0x80063BC8(work, 2, 0, n): talk kind 2
    if(x.message)open(*x.message);                        // 0x80053A08(0, n)
    if(x.hide_self)o.w.flags_00=uint8_t(o.w.flags_00&~2u);
    if(x.released){o={};st04_kids_[i].reset();st03_object_current_[i]=nullptr;return;}   // 0x80031824
    t.checkable=true;   // 0x80051B68
    if(x.anim_request)t.anim_request=x.anim_request;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st05_event12(const RuntimeInputFrame& in){
    // Event 0x0C (0x80105220): scene 0 0x801052D8, then the eight controller slots
    // (the four of 0x8010602C), then 0x619..0x61C are cleared.
    auto& ev=st03_event8_;
    St05Event12Inputs e;
    if(ev.state==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
    e.subphase_2=!source_fade_callback_.running&&!source_fade_intents_.count;   // CANDIDATE, as for event 8
    e.window_open=dialogue_.active;e.cd_busy=false;
    e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    const uint8_t id=ev.event;
    const auto st=step_st05_event12_801052d8(ev,*st05_event12_profile_,e);
    const auto& step=st.base;
    if(step.player){
        const auto& t=*step.player;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(t.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(t.position[a]));}
        player_.bytes[8]=3;player_.bytes[9]=1;
        wr16w(player_,0x440,0);wr16w(player_,0x444,0);if(t.heading)wr16w(player_,0x442,*t.heading);
        player_.bytes[0x448]=48;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
    }
    for(uint8_t i=0;i<st.flag_clear_count;++i)set_story_flag(st.flags_clear[i],false);
    for(uint8_t i=0;i<st.flag_set_count;++i)set_story_flag(st.flags_set[i],true);
    if(st.spawn_set&&!st.release_set){st03_area1_object_set_=*st.spawn_set;spawn_st03_object_set(*st.spawn_set);}
    if(st.spawn_controllers)for(uint8_t k=0;k<4;++k)st05_controllers_[k]={true,k,0,0};
    for(uint8_t m=0;m<step.message_count;++m){
        if(dialogue_.active)break;
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),step.messages[m]});}catch(const std::exception&){}
    }
    if(step.skipped){if(dialogue_.active)stop_dialogue();st05_controllers_={};}
    if(st.stop_controllers)st05_controllers_={};
    if(step.player_release)source_player_event_release_80042314(player_);
    if(st.release_set){release_st03_objects();if(st.spawn_set){st03_area1_object_set_=*st.spawn_set;spawn_st03_object_set(*st.spawn_set);}}
    if(step.flag_set)set_story_flag(*step.flag_set,true);
    if(step.ended)set_story_flag(uint16_t(0x380u+id),true);   // 0x8001D9F0
    if(step.unsupported_scene)ev.active=false;
    // The controllers (0x8010573C / 0x8010582C / 0x80105944 / 0x80105AA8).
    std::array<bool,0x20> f600{};for(uint16_t i=0;i<0x20;++i)f600[i]=story_flag(uint16_t(0x600+i));
    for(size_t k=0;k<st05_controllers_.size();++k){
        const auto t=step_st05_controller(st05_controllers_[k],f600);
        if(t.flag_clear){set_story_flag(*t.flag_clear,false);f600[*t.flag_clear-0x600]=false;}
        auto& o=st03_objects_[k];
        if(t.object_action&&o.w.live){o.w.state_09=*t.object_action;o.w.sub_0a=0;o.w.byte_0b=0;if(st05_actors_[k])st05_actors_[k]->phase_0a=0;}   // +9 = n, +0x0A (h) = 0
        if(t.release_object&&o.w.live){o={};st03_object_current_[k]=nullptr;}   // 0x80105E2C
        if(t.flag_set)set_story_flag(*t.flag_set,true);
    }
    for(uint16_t n=0x619;n<=0x61C;++n)set_story_flag(n,false);
    st03_event8_step_=step;
}
void RuntimeSession::update_st05_actor(size_t i){
    // Tron 0x80117490 / Servbot 0x8010BD0C (state 1): rand into +0x36A, action +9,
    // then 0x800322A8 on a changed request else 0x80032488 (source_st05_s8.h).
    auto& o=st03_objects_[i];auto& a=*st05_actors_[i];auto& t=st03_object_ticks_[i];
    const uint8_t before=a.request_ac;
    St05ActorInputs in;
    in.action_09=o.w.state_09;
    in.self=o.w.raw_14;in.heading=o.w.rot_54[1];
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand=uint16_t((st03_npc_seed_>>16)&0x7FFFu);   // CANDIDATE: local seed
    in.animation_finished=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.anim_a6=int8_t(st03_object_cursor_[i].opaque_a6);
    in.angle_steps=actor_angle_steps_;
    const auto x=step_st05_actor(a,in);
    o.w.sub_0a=a.phase_0a;
    if(x.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*x.heading_add))&0xFFFu);
    if(x.walk&&reference_tables_){
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*x.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(x.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound,0,0);   // 215/218 are 0x8001A050 (CANDIDATE: flat)
    if(x.flag_set)set_story_flag(*x.flag_set,true);
    const bool changed=a.request_ac!=before||!st03_object_current_[i];
    if(changed)t.anim_request=a.request_ac;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st06_event(const RuntimeInputFrame& in){
    // Events 0x0D (0x80101AF4 + controllers 0x80123188) and 0x0B (0x801012CC).
    auto& ev=st03_event8_;const auto& p=*st06_event_profile_;
    St06EventInputs e;
    {const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
    e.window_open=dialogue_.active;e.fade_busy=!source_fade_idle();   // 0x80098A72 != 0
    e.subphase_2=!source_fade_callback_.running&&!source_fade_intents_.count;
    e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;e.flag_604=story_flag(0x604);
    e.actors_ready=st03_objects_[0].w.live&&st03_objects_[1].w.live;
    const uint8_t id=ev.event;
    const auto st=id==13?step_st06_event13_80101af4(ev,p,e):id==98?step_st06_event98_801081b0(ev,p,e):step_st06_event11_801012cc(ev,p,e);
    const auto& step=st.base;
    if(st.fade)(void)start_source_fade_80017c30(*st.fade);   // 0x80017C30 (0x0D: 10; 0x0B skip: 9, then 1)
    for(uint8_t i=0;i<st.flag_clear_count;++i)set_story_flag(st.flags_clear[i],false);
    if(step.player){
        const auto& t=*step.player;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(t.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(t.position[a]));}
        player_.bytes[8]=3;player_.bytes[9]=1;wr16w(player_,0x440,0);wr16w(player_,0x444,0);if(t.heading)wr16w(player_,0x442,*t.heading);
        player_.bytes[0x448]=48;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
    }
    if(step.player_anim_448)player_.bytes[0x448]=*step.player_anim_448;
    if(step.player_hide)player_.bytes[0]=uint8_t(player_.bytes[0]&~2u);
    if(step.player_show)player_.bytes[0]=uint8_t(player_.bytes[0]|2u);
    if(st.spawn_controllers)for(uint8_t k=0;k<3;++k)st06_controllers_[k]={true,k,0,0};
    if(st.stop_controllers)st06_controllers_={};
    if(st.spawn11){spawn_st03_record(p.spawns11[0]);spawn_st03_record(p.spawns11[1]);
        for(size_t k:{size_t(0),size_t(1)})if(st03_objects_[k].w.live){st03_objects_[k].w.flags_00|=2u;st03_objects_[k].w.state_08=1;}}
    if(st.talker)st06_talker_=*st.talker;
    if(st.spawn98)for(size_t k=0;k<4;++k){
        spawn_st03_record(p.spawns98[k]);auto& o=st03_objects_[p.spawns98[k].slot];o.w.flags_00|=2u;
        if(k<2)st06_chasers_[p.spawns98[k].slot]=St06Chaser{k==0?St06ChaserKind::Tron:St06ChaserKind::Dog};
    }
    if(st.release98)for(size_t k=0;k<4;++k)if(st.release98&(1u<<k)){const size_t sl=p.spawns98[k].slot;st03_objects_[sl]={};st06_chasers_[sl].reset();st03_object_current_[sl]=nullptr;}
    if(st.area_state_zero)st06_area_state_=0;
    for(uint8_t m=0;m<step.message_count;++m){
        if(dialogue_.active)break;
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),step.messages[m]});}catch(const std::exception&){}
    }
    if(step.skipped&&dialogue_.active)stop_dialogue();
    if(step.flag_set)set_story_flag(*step.flag_set,true);
    if(step.player_release)source_player_event_release_80042314(player_);
    if(st.release11)for(size_t k:{size_t(0),size_t(1)}){st03_objects_[k]={};st03_object_current_[k]=nullptr;}
    if(step.ended)set_story_flag(uint16_t(0x380u+id),true);
    if(st.area_cut){   // 0x800C356E / 0x356F: an area cut within the stage (event 0x0D: stage 6 area 1)
        SourcePostWinHandoff h;h.raw[12]=2;h.raw[14]=(*st.area_cut)[0];h.raw[15]=(*st.area_cut)[1];h.raw[16]=2;h.raw[17]=0xFF;   // 0x356C / 0x3570 = 2 (CANDIDATE), 0x3571 = 0xFF
        h.stage=(*st.area_cut)[0];h.area=(*st.area_cut)[1];
        source_post_win_handoff_=h;++source_post_win_generation_;
    }
    if(step.unsupported_scene)ev.active=false;
    // The controllers (event 0x0D).
    std::array<bool,0x20> f600{};for(uint16_t i=0;i<0x20;++i)f600[i]=story_flag(uint16_t(0x600+i));
    for(auto& c:st06_controllers_){
        const auto t=step_st06_controller(c,f600,dialogue_.active);
        for(uint8_t i=0;i<t.flag_clear_count;++i){set_story_flag(t.flags_clear[i],false);f600[t.flags_clear[i]-0x600]=false;}
        for(uint8_t i=0;i<t.flag_set_count;++i){set_story_flag(t.flags_set[i],true);f600[t.flags_set[i]-0x600]=true;}
        if(t.player){const auto& pt=*t.player;
            for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(pt.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(pt.position[a]));}
            player_.bytes[8]=3;player_.bytes[9]=1;wr16w(player_,0x440,0);wr16w(player_,0x444,0);if(pt.heading)wr16w(player_,0x442,*pt.heading);
            player_.bytes[0x448]=48;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);}
        if(t.player_anim_448)player_.bytes[0x448]=*t.player_anim_448;
        if(t.player_heading_add)wr16w(player_,0x442,uint16_t((rd16w(player_,0x442)+uint16_t(*t.player_heading_add))&0xFFFu));
        auto& g3=st03_objects_[3];auto& g4=st03_objects_[4];
        if(t.guard3_action&&g3.w.live){g3.w.state_09=*t.guard3_action;g3.w.sub_0a=0;if(st06_guards_[3])st06_guards_[3]->phase_0a=0;}
        if(t.guard3_point&&g3.w.live)g3.w.byte_0d=*t.guard3_point;
        if(t.guard3_heading&&g3.w.live)g3.w.rot_54[1]=*t.guard3_heading;
        if(t.guard4_action&&g4.w.live){g4.w.state_09=*t.guard4_action;g4.w.sub_0a=0;if(st06_guards_[4])st06_guards_[4]->phase_0a=0;}
        if(t.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*t.message});}catch(const std::exception&){}
    }
    // Event 0x0B: the talker plays request 8 while a window is up (+0xAC = 8, +0xAD = 0xFF).
    if(id==11&&st06_talker_&&dialogue_.active){
        const size_t k=*st06_talker_==1?0:1;const auto& bank=st03_object_models_[k].bank;
        if(st03_objects_[k].w.live&&bank&&st03_objects_[k].w.pose_ac!=8){
            st03_objects_[k].w.pose_ac=8;st03_object_current_[k]=find_actor_animation_request(*bank,8);
            if(st03_object_current_[k])(void)actor_sequence_reset(st03_object_cursor_[k],st03_object_current_[k]->sequence.records.data(),st03_object_current_[k]->sequence.records.size());
        }
    }
    st03_event8_step_=step;
}
void RuntimeSession::update_st06_guard(size_t i){
    auto& o=st03_objects_[i];auto& g=*st06_guards_[i];auto& t=st03_object_ticks_[i];
    const uint8_t before=g.request_ac;
    St06GuardInputs in;in.action_09=o.w.state_09;in.point_0d=o.w.byte_0d;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.window_up=dialogue_.active;
    in.animation_finished=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.anim_a6=int8_t(st03_object_cursor_[i].opaque_a6);
    in.self=o.w.raw_14;in.heading=o.w.rot_54[1];in.angle_steps=actor_angle_steps_;
    const auto x=step_st06_guard(g,in);
    o.w.sub_0a=g.phase_0a;
    if(x.clear_player_target)player_check_npc_.reset();
    if(x.flag_set)set_story_flag(*x.flag_set,true);
    if(x.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*x.heading_add))&0xFFFu);
    if(x.walk&&reference_tables_){
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*x.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(x.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound,0,0);
    t.checkable=true;   // 0x80051B68(work, 3, -1)
    const bool changed=g.request_ac!=before||!st03_object_current_[i];
    if(changed)t.anim_request=g.request_ac;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::spawn_st05_tron_dog(){
    // 0x801016F0: Tron (0x80031498, family 0x40 class 9 +4 = 5) and the dog
    // (0x80031418, class 0x2A) straight into free pool entries. The port's
    // slot choice (the last two) is CANDIDATE: the original takes the first free ones.
    const auto make=[&](size_t slot,uint8_t family,uint8_t cls,uint8_t v,const std::array<int16_t,3>& pos){
        St03ObjectRecord r;r.slot=uint8_t(slot);r.family=family;r.object_class=cls;r.subtype=v;r.byte_04=v;r.position=pos;r.heading=0;
        spawn_st03_record(r);st03_objects_[slot].w.flags_00|=2u;
    };
    const size_t ts=kSt03ObjectSlots-1,ds=kSt03ObjectSlots-2;
    make(ts,0x40,9,5,kSt05PoleTronPos);st05_pole_trons_[ts]=St05PoleTron{};st05_tron_slot_=ts;
    make(ds,0x20,0x2A,0,kSt05DogPos);st05_dogs_[ds]=St05Dog{};st05_dog_slot_=ds;
    st03_objects_[ds].w.rot_54[1]=1024;   // oracle m3_24: the dog faces 1024 (+0x56)
}
void RuntimeSession::apply_st05_s8d_tick(size_t i,const St05S8dTick& x){
    auto& o=st03_objects_[i];auto& t=st03_object_ticks_[i];
    if(x.event_busy)st05_event_busy_=true;
    if(x.clear_player_target)player_check_npc_.reset();
    if(x.player_toggle)player_.bytes[0]=uint8_t(player_.bytes[0]^2u);
    if(x.player_hide)player_.bytes[0]=uint8_t(player_.bytes[0]&~2u);
    if(x.player_show)player_.bytes[0]=uint8_t(player_.bytes[0]|2u);
    if(x.player_bd20_set)player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x20u);
    if(x.player_bd20_clear)player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]&~0x20u);
    if(x.player_lock){
        // +8 = 3, +9 = 0. The targets are set to the pose so state 3 holds the player
        // in place (CANDIDATE: the original leaves +0x428.. as they were).
        player_.bytes[8]=3;player_.bytes[9]=0;
        for(size_t k=0;k<8;++k){player_.bytes[0x438+k]=player_.bytes[0x14+k];player_.bytes[0x440+k]=player_.bytes[0x54+k];}
        for(size_t k=0;k<16;++k)player_.bytes[0x428+k]=player_.bytes[0x1C+k];
    }
    if(x.player_anim_448)player_.bytes[0x448]=*x.player_anim_448;
    if(x.player_heading_442)wr16w(player_,0x442,*x.player_heading_442);
    if(x.player_push){
        for(size_t a:{size_t(0),size_t(2)}){
            const int32_t v=rd32w(player_,0x428+a*4)+(*x.player_push)[a/2]*256;
            wr32w(player_,0x428+a*4,v);wr16w(player_,0x438+a*2,uint16_t(reference_fixed_to_short_80030150(v)));
        }
    }
    if(x.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*x.message});}catch(const std::exception&){}
    // x.music (0x8001D854) / x.word_800ad146: not consumed by the port (as for event 0x0C).
    if(x.sound_at)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound_at,0,0);   // 0x8001A050 (CANDIDATE: flat)
    if(x.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound_8001a008,0,0);
    if(x.flag_set)set_story_flag(*x.flag_set,true);
    if(x.visible)o.w.flags_00|=2u;
    if(x.heading_set)o.w.rot_54[1]=uint16_t(*x.heading_set&0xFFFu);
    if(x.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*x.heading_add))&0xFFFu);
    if(x.teleport_xz){
        o.w.fixed_1c[0]=int32_t(uint32_t(uint16_t((*x.teleport_xz)[0]))<<16);o.w.fixed_1c[2]=int32_t(uint32_t(uint16_t((*x.teleport_xz)[1]))<<16);
        o.w.raw_14[0]=(*x.teleport_xz)[0];o.w.raw_14[2]=(*x.teleport_xz)[1];
    }
    if(x.z_fixed_add){o.w.fixed_1c[2]+=*x.z_fixed_add;o.w.raw_14[2]=reference_fixed_to_short_80030150(o.w.fixed_1c[2]);}
    if(x.walk&&reference_tables_){
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],*x.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(x.event_free)st05_event_busy_=false;
    t.checkable=true;   // 0x8002C8CC / 0x80051B68
    if(x.anim_request||!st03_object_current_[i])t.anim_request=x.anim_request?*x.anim_request:o.w.pose_ac;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st05_pole_tron(size_t i){
    auto& tr=*st05_pole_trons_[i];
    St05PoleTronInputs in;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.window_open=dialogue_.active;in.camera_busy=false;   // CANDIDATE: 0x80039FAC is not applied
    in.anim_a4=0;   // +0xA4 (footstep frames) is not exposed by the port's cursor: sound 274 not played
    apply_st05_s8d_tick(i,step_st05_pole_tron(tr,in));
}
void RuntimeSession::update_st05_dog(size_t i){
    auto& o=st03_objects_[i];auto& d=*st05_dogs_[i];
    St05DogInputs in;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.flag_640=story_flag(0x640);
    // 0x80042238 only from state 4 step 0 (0x80117FC4): it sets player +0xBD 0x40, which zeroes the pad.
    if(d.state_08==4&&d.step_09==0&&d.sub_0b==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);in.player_ready=ready&&*ready;}
    in.cd_busy=false;in.camera_busy=false;in.window_open=dialogue_.active;
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand=uint16_t((st03_npc_seed_>>16)&0x7FFFu);   // CANDIDATE: local seed
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand2=uint16_t((st03_npc_seed_>>16)&0x7FFFu);
    const int32_t px=rds16w(player_,0x14),py=rds16w(player_,0x16),pz=rds16w(player_,0x18);
    const int32_t dx=px-o.w.raw_14[0],dy=py-o.w.raw_14[1],dz=pz-o.w.raw_14[2];
    {uint64_t sq=uint64_t(int64_t(dx)*dx+int64_t(dy)*dy+int64_t(dz)*dz),r=0;while((r+1)*(r+1)<=sq)++r;in.distance=uint32_t(r);}   // 0x8007A578
    in.heading=o.w.rot_54[1];
    if(const auto h=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],px,pz,actor_angle_steps_))in.heading_to_player=uint16_t(*h&0xFFF);
    if(const auto h=source_heading_80031198(px,pz,o.w.raw_14[0],o.w.raw_14[2],actor_angle_steps_))in.heading_player_to_dog=uint16_t(*h&0xFFF);
    in.turn_to_player=class20_03_turn_step(in.heading_to_player,in.heading,128);
    if(reference_tables_){in.rsin=reference_rsin_8007a060(*reference_tables_,in.heading_to_player);in.rcos=reference_rcos_8007a12c(*reference_tables_,in.heading_to_player);}
    apply_st05_s8d_tick(i,step_st05_dog(d,in));
}
void RuntimeSession::update_st05_mech_shots(){
    // S11: item class 1 (0x801204C4) for each mech shot. Its 0x800341BC proxy (radius +0x98, a3 0xA000,
    // 0x08000000 | +0x0E, stack20 128) is resolved here against the player point like the rider
    // bullets: a swept test against radius + the player's 32 (CANDIDATE), delivered through
    // deliver_player_hit_target; the item sees the hit next tick (+0xBC & 0x02000000). 0x80049C24 (the
    // wall test) is not run (CANDIDATE: walls do not stop shots; the floor does, y >= 0).
    const std::array<int32_t,3> pp{{rds16w(player_,0x14),int32_t(rds16w(player_,0x16))-86,rds16w(player_,0x18)}};
    for(auto& r:st05_mech_shots_){
        const std::array<int32_t,3> a{{r.s.pos_14[0],r.s.pos_14[1],r.s.pos_14[2]}};
        const bool ending=r.s.state_08>=2;
        // 0x80049C24 (the wall / floor test) stands in as the arena floor: y >= -1 (CANDIDATE).
        const auto t=step_st05_item_shot(r.s,r.hit?0x02000000u:0u,r.s.state_08==1&&r.s.pos_14[1]+r.s.vel_44[1]/256>=-1);
        if(ending&&t.released){
            // 0x8012098C: missile burst 0x801209F8 (+0 7, +2 0x80, +3 0x42, +0x38 = shot +0x14: the
            // effect-128 proxy that damages the player) or bullet spark 0x80120A38 (3, 0x83, 0, x / -1 / z).
            E0EffectRequest fx;
            if(r.s.type_0f&1u){fx.work00=7;fx.subtype02=0x80;fx.parameter03=0x42;fx.lane_offset=0x38;fx.lane_count=4;
                fx.lanes={{r.s.pos_14[0],r.s.pos_14[1],r.s.pos_14[2],0}};}
            else{fx.work00=3;fx.subtype02=0x83;fx.parameter03=0;fx.lane_offset=0x1C;fx.lane_count=3;
                fx.lanes={{r.s.pos_14[0],int16_t(-1),r.s.pos_14[2],0}};}
            fx.source=0x8012098Cu;e0_effects_.push_back(fx);
        }
        r.hit=false;++r.ticks;
        if(!r.s.live){
            if(st05_mech_shot_ends_.size()<64)st05_mech_shot_ends_.push_back({r.s.type_0f,int32_t(std::sqrt(r.min_d2<1e17?r.min_d2:0.0)),r.ticks,r.hit_ever,r.s.pos_14});
            continue;
        }
        if(!t.proxy)continue;
        const std::array<int32_t,3> e{{r.s.pos_14[0],r.s.pos_14[1],r.s.pos_14[2]}};
        double u=0;{double num=0,den=0;for(size_t c=0;c<3;++c){num+=double(pp[c]-a[c])*(e[c]-a[c]);den+=double(e[c]-a[c])*(e[c]-a[c]);}if(den>0)u=std::clamp(num/den,0.0,1.0);}
        double d2=0;for(size_t c=0;c<3;++c){const double q=a[c]+u*(e[c]-a[c])-pp[c];d2+=q*q;}
        const double rr=double(r.s.radius_98)+32.0;
        r.min_d2=std::min(r.min_d2,d2);
        if(d2<=rr*rr&&player_hit_proxy_admitted()){
            r.hit_ever=true;
            deliver_player_hit_target(0x08000000u|uint32_t(uint8_t(r.s.damage_0e)),0xA000u,r.s.pos_14,0);
            r.hit=true;
        }
    }
    st05_mech_shots_.erase(std::remove_if(st05_mech_shots_.begin(),st05_mech_shots_.end(),[](const St05MechShotRuntime& r){return !r.s.live;}),st05_mech_shots_.end());
}
void RuntimeSession::update_st05_bullets(){
    // 0x80126D98 for rider bullets: move by the velocity, a swept hit (0x8003430C, radius 32,
    // packet 0x08000005) on the player, released on a hit or at the end of its life (CANDIDATE: 60).
    const std::array<int32_t,3> pp{{rds16w(player_,0x14),int32_t(rds16w(player_,0x16))-128,rds16w(player_,0x18)}};
    for(auto& b:st05_bullets_){
        if(b.life<=0)continue;
        const std::array<int32_t,3> a{{b.pos[0]>>16,b.pos[1]>>16,b.pos[2]>>16}};
        for(size_t c=0;c<3;++c)b.pos[c]+=b.vel[c];
        const std::array<int32_t,3> e{{b.pos[0]>>16,b.pos[1]>>16,b.pos[2]>>16}};
        // Closest point of segment a..e to the player point, against radius 32 + the player's 0x20.
        double t=0;{double num=0,den=0;for(size_t c=0;c<3;++c){num+=double(pp[c]-a[c])*(e[c]-a[c]);den+=double(e[c]-a[c])*(e[c]-a[c]);}if(den>0)t=std::clamp(num/den,0.0,1.0);}
        double d2=0;for(size_t c=0;c<3;++c){const double q=a[c]+t*(e[c]-a[c])-pp[c];d2+=q*q;}
        if(d2<=64.0*64.0&&player_hit_proxy_admitted()){
            deliver_player_hit_target(0x08000005u,0xA000u,{{int16_t(e[0]),int16_t(e[1]),int16_t(e[2])}},0);
            b.life=0;continue;
        }
        --b.life;
    }
    st05_bullets_.erase(std::remove_if(st05_bullets_.begin(),st05_bullets_.end(),[](const St05Bullet& b){return b.life<=0;}),st05_bullets_.end());
}
void RuntimeSession::update_st05_riders_and_key(){
    // S10: the riders (0x80111F80) and the key (0x80122BA4), after the tanks this frame.
    const auto rider_slot=[&](size_t index)->std::optional<size_t>{
        for(size_t q=0;q<st05_riders_.size();++q)if(st05_riders_[q]&&!st05_riders_[q]->r.gone&&st05_riders_[q]->r.index_03==index)return q;
        return std::nullopt;};
    // The key pass (tank state 1, 0x80113E74): once per frame while a tank runs state 1.
    bool any_state1=false;for(const auto& t:st05_tanks_)if(t&&t->state_08==1)any_state1=true;
    if(any_state1&&st05_tank_data_){
        const auto pair=st05_key_pass_80113e74(st05_key_pass_,*st05_tank_data_,frame_counter_,[&](size_t index,St05Rider*& r,std::array<int16_t,3>& pos){
            const auto q=rider_slot(index);if(!q)return false;r=&st05_riders_[*q]->r;pos=st05_riders_[*q]->pos;return true;});
        if(pair)for(size_t q=0;q<st05_tanks_.size();++q)
            if(st05_tanks_[q]&&(st05_tanks_[q]->index_03==pair->a||st05_tanks_[q]->index_03==pair->b)){st05_tanks_[q]->behaviour_09=10;st05_tanks_[q]->sub_0a=0;}
    }
    for(auto& rr:st05_riders_){   // partner inputs for the pass
        if(!rr||rr->r.gone||(rr->r.behaviour_09!=7&&rr->r.behaviour_09!=8))continue;
        const auto q=rider_slot(rr->r.partner);
        if (q) {
            const auto& other=st05_riders_[*q]->pos;
            if (auto h=source_heading_80031198(rr->pos[0],rr->pos[2],other[0],other[2],actor_angle_steps_))
                rr->r.partner_heading=uint16_t(*h&4095);
        }
        const uint8_t pe=q?st05_riders_[*q]->r.byte_0e:0;
        rr->r.partner_ready=(pe&(rr->r.behaviour_09==8?0x50u:0x10u))!=0;
    }
    const int32_t ppx=rds16w(player_,0x14),ppy=rds16w(player_,0x16),ppz=rds16w(player_,0x18);
    bool alert_all=false;
    for(size_t slot=0;slot<st05_riders_.size();++slot){
        auto& rr=st05_riders_[slot];
        if(!rr||rr->r.gone)continue;
        {const int32_t dx=ppx-rr->pos[0],dz=ppz-rr->pos[2];rr->r.player_dist2=uint32_t(dx*dx+dz*dz);}   // CANDIDATE: +0x80 planar
        // CANDIDATE: player chest and seat stand in for player joint 8 and the two gun pivots.
        if (rr->r.behaviour_09>=3 && rr->r.behaviour_09<=6) {
            if (auto h=source_heading_80031198(rr->pos[0],rr->pos[2],ppx,ppz,actor_angle_steps_))
                rr->r.aim_heading=uint16_t(*h&4095);
            const auto planar=int16_t(std::min(32767.,std::sqrt(double(rr->r.player_dist2))));
            if (auto pitch=source_heading_80031198(0,0,planar,int16_t(rr->pos[1]-ppy+128),actor_angle_steps_))
                rr->r.aim_pitch=uint16_t(*pitch&4095);
        }
        const auto s=step_st05_rider(rr->r,rr->tank_heading,st05_shooter_);
        st03_objects_[slot].byte_0f=rr->r.tank_flags;
        rr->rider.tick(st05_rider_models_[rr->r.index_03],s.anim_request.value_or(rr->rider.request));
        if (s.second_sound) queue_object_sound(*s.second_sound,rr->pos);
        if (rr->r.hop>0) {
            // 0x8010A21C and 0x80109F84: 15 ticks up, hold 8, down 8.
            const int t=rr->r.hop;
            rr->hop_pos=rr->pos;
            if (auto pose=rr->rider.pose(st05_rider_models_[rr->r.index_03])) rr->hop_pos[1]+=pose->root_translation[1];
            rr->hop_pos[1]+=int16_t(-0xd0-4*std::min(t,15)+8*std::max(t-23,0));
            rr->hop.tick(st05_hop_model_,t<=23?0x30:0x11);
            if (rr->r.behaviour_09==8 && t<=15 && st05_key_) {
                auto& key=*st05_key_;
                key.pos=rr->hop_pos; key.pos[1]-=0x50;
                key.k.state_08=1; key.k.behaviour_09=5; key.k.heading=rr->r.heading;
            }
        }
        if(s.alert_all)alert_all=true;
        if(s.next_shooter)st05_shooter_=uint8_t((st05_shooter_+1)%3);
        if(s.fire){   // 0x80112990: a class-46 bullet from the gun arm (CANDIDATE: the rider at y - 160), aimed at the player
            const std::array<int32_t,3> o{{rr->pos[0],rr->pos[1]-160,rr->pos[2]}};
            const int64_t dx=ppx-o[0],dy=(ppy-128)-o[1],dz=ppz-o[2];
            const double len=std::sqrt(double(dx*dx+dy*dy+dz*dz));
            if(len>1.0){
                St05Bullet b;const double k=100.0*65536.0/len;   // 0x80126BE0: 25/4 of the unit vector -> 100 units per tick
                b.vel={{int32_t(dx*k),int32_t(dy*k),int32_t(dz*k)}};
                for(size_t c=0;c<3;++c)b.pos[c]=int32_t(o[c]*65536)+int32_t(int64_t(b.vel[c])*7/4);   // 0x80126C5C: 7 * 64 ahead
                b.life=60;st05_bullets_.push_back(b);
            }
        }
        if(s.sound_at)queue_object_sound(*s.sound_at,rr->pos);
        if (s.throw_key && st05_key_) {
            if (auto q=rider_slot(rr->r.partner)) {
                auto& receiver=*st05_riders_[*q];
                auto target=receiver.pos;
                if (auto pose=receiver.rider.pose(st05_rider_models_[receiver.r.index_03])) target[1]+=pose->root_translation[1];
                target[1]-=0x140;
                auto& key=*st05_key_;
                for (size_t c=0;c<3;++c) key.fixed[c]=int32_t(key.pos[c])*65536;
                receiver.r.partner_threw=true;
                receiver.r.catch_ca=launch_st05_key(key.k,key.pos,target);
            }
        }
        if (s.caught && st05_key_) { st05_key_->k.behaviour_09=1; st05_key_->k.sub_0a=0; }
        if(s.pass_done){st05_key_pass_.active=false;st05_key_pass_.cooldown=240;}
        if(s.drop_key&&st05_key_){   // 0x801125C8: key +9 = 3 at the rider (+0x1C..)
            st05_key_->pos=rr->pos;st05_key_->floor_y=rr->floor_y;st05_key_->live=true;
            st05_key_->k.behaviour_09=3;st05_key_->k.sub_0a=0;
        }
        if(s.release)rr.reset();
    }
    if(alert_all)for(auto& rr:st05_riders_)if(rr&&!rr->r.gone)rr->r.byte_0f|=1u;   // 0x8011274C: riders 0..2 +0x0F |= 1
    update_st05_bullets();
    update_st05_mech_shots();
    if(st05_key_&&st05_key_->live){
        auto& key=*st05_key_;
        St05KeyInputs in;in.pos=key.pos;
        in.player={{rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)}};
        // A wrecked receiver cannot catch. Keep running 0x80122E88 until
        // the key settles, then enter the same pickup path as a direct drop.
        // CANDIDATE: use the tank floor for 0x8004B414 in the flat plaza.
        in.ground=(key.k.behaviour_09==3 || key.k.behaviour_09==2) &&
            key.k.sub_0a==1 && key.pos[1]>=key.floor_y;
        if(reference_tables_)in.sin_800bbcf8=int16_t(reference_rsin_8007a060(*reference_tables_,uint16_t(key.k.bob_c4*64)));   // CANDIDATE: 0x800BBCF8 as rsin
        const auto s=step_st05_key(key.k,in);
        if (s.move) for (size_t c=0;c<3;++c) {
            key.fixed[c]=int32_t(uint32_t(key.fixed[c])+uint32_t((*s.move)[c]));
            key.pos[c]=reference_fixed_to_short_80030150(key.fixed[c]);
        }
        if (s.move && key.pos[1]>=key.floor_y) {
            key.pos[1]=key.floor_y; key.fixed[1]=int32_t(key.floor_y)*65536;
            if (key.k.behaviour_09==0) st05_key_pass_.active=false;
        }
        if(s.y_set)key.pos[1]=std::min<int16_t>(*s.y_set,key.floor_y);
        if(s.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*s.sound_8001a008,0,0);
        if(s.flag_set)set_story_flag(*s.flag_set,true);
        if(s.release)key.live=false;
    }
}
void RuntimeSession::update_st05_tank(size_t i){
    // S10: a Servbot tank (0x801137AC, source_st05_tanks.h).
    auto& o=st03_objects_[i];auto& k=*st05_tanks_[i];auto& t=st03_object_ticks_[i];
    if(k.state_08==0xFF)return;   // the wreck: +0 &= ~3
    St05TankInputs in;
    in.x=o.w.raw_14[0];in.z=o.w.raw_14[2];
    in.player_x=rds16w(player_,0x14);in.player_z=rds16w(player_,0x18);
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand=uint16_t((st03_npc_seed_>>16)&0x7FFFu);   // CANDIDATE: local seed (0x8007FE50)
    in.damage_31c=st05_tank_hit_targets_[i].packet_00;
    in.anim_ended=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.floor=true;   // CANDIDATE: 0x8003648C (the tank's floor test) is not run
    in.flag_605=story_flag(0x605);in.flag_610=story_flag(0x610);
    {const int32_t dx=in.player_x-in.x,dz=in.player_z-in.z;in.player_dist2_80=uint32_t(dx*dx+dz*dz);}   // CANDIDATE: +0x80 as the planar distance^2
    if(st05_riders_[i]){in.rider_0e=st05_riders_[i]->r.byte_0e;in.rider_0f=st05_riders_[i]->r.byte_0f;}
    // The rider's +0x0C word as behaviour 10 reads it: 0x20000 while its pass runs (CANDIDATE).
    in.rider_0c=(st05_riders_[i]&&(st05_riders_[i]->r.behaviour_09==7||st05_riders_[i]->r.behaviour_09==8))?0x20000u:0u;
    const bool reverse=(k.blk.flags&kTankBlkReverse)!=0;
    const uint16_t h=uint16_t(reverse?(k.heading_56+2048)&0xFFF:k.heading_56);
    if(const auto ht=source_heading_80031198(in.x,in.z,k.blk.target_x,k.blk.target_z,actor_angle_steps_)){
        in.heading_to_target=uint16_t(*ht);
        in.turn_to_target=class20_03_turn_step(uint16_t(*ht),h,k.turn_66);
        in.turn_to_target_2048=class20_03_turn_step(uint16_t(*ht),h,2048);
    }
    if(const auto hp=source_heading_80031198(in.x,in.z,in.player_x,in.player_z,actor_angle_steps_))in.heading_to_player=uint16_t(*hp);
    const auto s=step_st05_tank(k,*st05_tank_data_,in);
    st05_tank_hit_targets_[i].packet_00=0;   // 0x801139D0: +0x31C = 0 after the registration
    o.w.rot_54[1]=k.heading_56;
    if(st05_riders_[i]){   // the tank's writes into its rider (+0x33C)
        auto& rd=st05_riders_[i]->r;const auto& w=s.rider;
        rd.byte_0e=uint8_t((rd.byte_0e|w.byte_0e_or)&w.byte_0e_and);if(w.byte_0e_set)rd.byte_0e=*w.byte_0e_set;
        rd.byte_0f=uint8_t(rd.byte_0f|w.byte_0f_or);
        if(w.behaviour_09){rd.behaviour_09=*w.behaviour_09;rd.sub_0a=0;}
        if(w.state_08)rd.state_08=*w.state_08;
        rd.heading=uint16_t((rd.heading+k.heading_56-st05_riders_[i]->tank_heading)&4095);
        st05_riders_[i]->tank_heading=k.heading_56;
    }
    if(s.walk&&reference_tables_){   // 0x8002FEA4(work, n, 0, 0)
        const auto d=reference_player_motion_delta(*reference_tables_,k.heading_56,*s.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t c=0;c<3;++c){o.w.fixed_1c[c]=int32_t(uint32_t(o.w.fixed_1c[c])+uint32_t(dv[c]));o.w.raw_14[c]=reference_fixed_to_short_80030150(o.w.fixed_1c[c]);}
    }
    if(s.sound_at)queue_object_sound(*s.sound_at,o.w.raw_14);
    for(const auto f:s.flags_set)set_story_flag(f,true);
    if(s.reset_key_pass){st05_key_pass_.active=false;st05_key_pass_.cooldown=8;}   // 0x80116444
    if(s.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*s.message});}catch(const std::exception&){}
    // s.gauge (0x8005D620), s.flash (+0x15E), s.explode (0x80031618 / 0x80047148) are presentation: not shown yet (CANDIDATE).
    if(s.release_self||k.state_08==0xFF){if(s.rider.state_08)st05_riders_[i].reset();o={};st05_tanks_[i].reset();st03_object_current_[i]=nullptr;return;}
    // 0x800341BC on the seat point (+0x180, y - 64): CANDIDATE: the pose point is not available, the
    // tank's position at y - 192 stands in. Only while drawn and block bit 8 is set.
    if(k.blk.flags&0x8u)st05_tank_proxy_requests_.push_back({{o.w.raw_14[0],int16_t(o.w.raw_14[1]-192),o.w.raw_14[2]},i});
    if(s.anim_request)t.anim_request=s.anim_request;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& rr=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],rr.data(),rr.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
    if (st05_riders_[i]) {
        auto& rr=*st05_riders_[i];
        rr.pos=o.w.raw_14; rr.floor_y=rr.pos[1];
        // 0x80111898 follows tank joint 0. At scale 512 the root units are 1:1.
        const auto* pose=bank ? select_st02_event4_actor_pose(*bank,o.w.pose_ac,st03_object_cursor_[i]) : nullptr;
        if (pose) {
            const auto& root=pose->root_translation;
            const auto d=player_pose_transform_point(player_pose_rotation_xyz(0,k.heading_56,0),
                {float(root[0]),float(root[1]),float(root[2])});
            rr.pos[0]+=int16_t(d.x); rr.pos[1]+=int16_t(d.y); rr.pos[2]+=int16_t(d.z);
        } else rr.pos[1]-=125; // CANDIDATE: m3_30 tank y=-1, seat y=-126
        rr.r.tank_flags=o.byte_0f;
    }
}
namespace {
uint32_t mech_isqrt(uint32_t v) noexcept {
    uint32_t r=0,b=1u<<30;while(b>v)b>>=2;
    while(b){if(v>=r+b){v-=r+b;r=(r>>1)+b;}else r>>=1;b>>=2;}
    return r;
}
} // namespace
void RuntimeSession::spawn_st05_mech(){
    // S11: 0x80031498 at event 6's end -> family 0x40 class 0 v0 (0x8011A9EC), state 0 (0x8011ADB4).
    size_t slot=kSt03ObjectSlots;
    for(size_t k=kSt03ObjectSlots;k-->0;)if(!st03_objects_[k].w.live){slot=k;break;}
    if(slot==kSt03ObjectSlots)return;   // CANDIDATE: the large-actor table is separate in the original
    St03ObjectRecord r;r.slot=uint8_t(slot);r.object_class=0;r.subtype=0;r.family=0x40;r.position=kSt05MechPos;
    spawn_st03_record(r);
    if(!st03_objects_[slot].w.live)return;
    St05Mech m;
    const std::array<int16_t,3> player{{rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)}};
    const auto st=init_st05_mech_8011adb4(m,0,0,int16_t(St05MechClass{}.life8),kSt05MechPos,player);
    st05_mech_=m;st05_mech_slot_=slot;st05_mech_hit_targets_={};
    // Target addresses (+0x450 + 16 k, the ninth +0x4D0, of the work at 0x800C3580): the bank keys a
    // row's identity on them, so equal ones would merge the nine parts (NeedsTarget).
    for(size_t k=0;k<9;++k)st05_mech_hit_targets_[k].source_address=0x800C3580u+0x450u+uint32_t(k)*16u;
    auto& o=st03_objects_[slot];o.w.flags_00|=2u;o.w.rot_54[1]=uint16_t(m.heading&0xFFF);
    o.w.word_158=0x04000400u;o.w.word_15c=1024;   // 0x8011AE38..: +0x158 = 0x04000400, +0x15C = 1024 (the pose scale)
    o.w.raw_14=m.pos_14;o.w.fixed_1c=m.fixed_1c;
    if(st.anim_request){
        o.w.pose_ac=*st.anim_request;const auto& bank=st03_object_models_[slot].bank;
        st03_object_current_[slot]=bank?find_actor_animation_request(*bank,*st.anim_request):nullptr;
        if(st03_object_current_[slot]&&actor_sequence_reset(st03_object_cursor_[slot],st03_object_current_[slot]->sequence.records.data(),
            st03_object_current_[slot]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[slot]=nullptr;
    }
}
void RuntimeSession::update_st05_mech(size_t i){
    // S11: the mech's tick (0x8011A9EC, source_st05_mech.h).
    auto& o=st03_objects_[i];auto& m=*st05_mech_;
    // Part points (+0x180 + 8 k) from the drawn pose (CANDIDATE: the float pose bridge stands in for the
    // GTE writes). Without a pose, oracle m3_32's offsets from +0x14 at the fight's start stand in.
    static constexpr std::array<std::array<int16_t,3>,14> kRest{{{{-4,-776,17}},{{-121,-645,-86}},{{-215,-521,-298}},
        {{-239,-235,-389}},{{140,-645,-40}},{{301,-520,-206}},{{355,-234,-284}},{{-146,-638,59}},{{-325,-518,210}},
        {{-386,-238,302}},{{114,-638,105}},{{229,-517,307}},{{257,-238,415}},{{-4,-776,17}}}};
    std::array<std::array<int16_t,3>,14> part{};
    for(size_t k=0;k<part.size();++k)for(size_t a=0;a<3;++a)part[k][a]=int16_t(m.pos_14[a]+kRest[k][a]);
    {
        const auto& md=st03_object_models_[i];
        const ActorPoseResource* pose=(md.mesh&&md.bank&&st03_object_current_[i])?select_st02_event4_actor_pose(*md.bank,o.w.pose_ac,st03_object_cursor_[i]):nullptr;
        if(pose){
            const auto mx=build_st02_event4_actor_matrices(*md.mesh,*pose,o.w);
            for(size_t k=0;k<part.size()&&k<mx.part_count;++k){
                const auto w=player_pose_transform_point(mx.world[k],{0.f,0.f,0.f});
                part[k]={{int16_t(std::lround(w.x)),int16_t(std::lround(w.y)),int16_t(std::lround(w.z))}};
            }
        }
    }
    St05MechInputs in;
    in.player={{rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)}};
    in.body_180=part[0];
    // 0x800B5558 (player +0x3A8): the player's position at y - 86 (oracle m3_32: (1391,-87,6436) for
    // (1391,-1,6436); CANDIDATE for other poses).
    in.player_point={{in.player[0],int16_t(in.player[1]-86),in.player[2]}};in.player_3aa=in.player_point[1];
    {const int32_t dx=in.player[0]-m.pos_14[0],dy=in.player[1]-m.pos_14[1],dz=in.player[2]-m.pos_14[2];
     in.dist_520=mech_isqrt(uint32_t(dx*dx)+uint32_t(dy*dy)+uint32_t(dz*dz));}   // CANDIDATE: +0x80 as the 3D distance^2
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand_442=uint16_t((st03_npc_seed_>>16)&0x7FFFu);   // CANDIDATE: local seed (0x8007FE50)
    in.anim_done=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.anim_frame_a4=st03_object_cursor_[i].frame_a4;
    in.player_life_6e=int16_t(hp_);
    in.refs=reference_tables_?&*reference_tables_:nullptr;in.angle_steps=actor_angle_steps_;
    // 0x8011DA0C reads last tick's proxy words (+0x450 + 16 k) at the top of the state-1 frame.
    if(m.state_08==1&&(m.flags_440&2u)){
        std::array<uint32_t,9> words{};for(size_t k=0;k<9;++k)words[k]=st05_mech_hit_targets_[k].packet_00;
        const auto h=st05_mech_hit_8011da0c(m,words,St05MechClass{},m.air_74==1);
        for(uint8_t k=0;k<h.sound_count;++k)queue_object_sound(h.sounds[k],m.pos_14);
    }
    for(auto& t:st05_mech_hit_targets_)t.packet_00=0;   // the frame zeroes the 9 words after its behaviour
    const auto s=step_st05_mech(m,in);
    o.w.raw_14=m.pos_14;o.w.fixed_1c=m.fixed_1c;o.w.rot_54[1]=uint16_t(m.heading&0xFFF);
    if(s.sound)queue_object_sound(*s.sound,m.pos_14);
    if(s.wave){   // 0x8011CC64: effect 7 / 0x80 / 0xFE (the effect-128 proxy, a3 0xA000) at the wave point,
                  // +0x38..+0x3F from the stack (x, -1, z, sp+22: uninitialized there, 0 here: CANDIDATE)
        E0EffectRequest fx;fx.work00=7;fx.subtype02=0x80;fx.parameter03=0xFE;fx.lane_offset=0x38;fx.lane_count=4;
        fx.lanes={{(*s.wave)[0],int16_t(-1),(*s.wave)[2],0}};fx.source=0x8011CC64u;e0_effects_.push_back(fx);
    }
    if(s.dust_cf8c)for(size_t k=0;k<4;++k){   // 0x8011CF8C: four 0x83 dusts at parts 3 / 6 / 9 / 12, y -20
        E0EffectRequest fx;fx.work00=3;fx.subtype02=0x83;fx.parameter03=3;fx.lane_offset=0x1C;fx.lane_count=3;
        fx.lanes={{part[3*k+3][0],int16_t(-20),part[3*k+3][2],0}};fx.source=0x8011CF8Cu;e0_effects_.push_back(fx);
    }
    if(s.shot){   // 0x80031518 + the launch (source_st05_mech_shot.h); the item's first update is next tick
        queue_object_sound(s.shot->sound,m.pos_14);
        if(st05_mech_shots_.size()<32)st05_mech_shots_.push_back({make_st05_mech_shot(*s.shot),false});   // CANDIDATE cap (item pool 0x8009CF88)
    }
    if(s.defeated_660)set_story_flag(0x660,true);   // 0x8001DA8C(1632): area 1 state 4 takes it from here (outside 1.0)
    if(s.released){o={};st05_mech_.reset();st05_mech_slot_.reset();st03_object_current_[i]=nullptr;return;}   // 0x8003187C
    // 0x8011D830 while +0x440 bit 8: parts 3 / 6 / 9 / 12, then 2 / 5 / 8 / 11, then part 0 pushed 128 ahead.
    if(m.flags_440&8u){
        for(uint8_t k=0;k<8;++k)st05_mech_proxy_requests_.push_back({part[k<4?3u*k+3u:3u*(k-4u)+2u],k});
        auto p0=part[0];
        if(in.refs&&in.refs->scalar_quarter_known){
            const int32_t a=int32_t(int16_t(m.heading))+2048;
            p0[0]=int16_t(p0[0]+(reference_rsin_8007a060(*in.refs,a)>>5));p0[2]=int16_t(p0[2]+(reference_rcos_8007a12c(*in.refs,a)>>5));
        }
        st05_mech_proxy_requests_.push_back({p0,8});
    }
    const auto& bank=st03_object_models_[i].bank;
    if(s.anim_request){
        o.w.pose_ac=*s.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*s.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& rr=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],rr.data(),rr.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st05_event6(const RuntimeInputFrame& in){
    // S10: event 6 (0x801017C4, source_st05_s10.h).
    if(!st05_event6_profile_){st05_event6_.ev.active=false;return;}
    St05Event6Inputs e;
    if(st05_event6_.ev.state==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
    e.fade_busy=false;e.fade_done=true;   // CANDIDATE: 0x8001D838 / 0x8001D58C / 0x8001D878 are not waited on
    e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    const auto st=step_st05_event6_801017c4(st05_event6_,*st05_event6_profile_,e);
    // st.spawn_records (family 0x40 ship / Tron, 0xE0, three Servbots 0x0C v6) are animated only by the
    // record callbacks, which are not ported: not spawned (CANDIDATE).
    if(st.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*st.sound_8001a008,0,0);
    if(st.player_place){
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(kSt05Event6Arrival[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(kSt05Event6Arrival[a]));}
        wr16w(player_,0x440,0);wr16w(player_,0x442,2048);wr16w(player_,0x444,0);
        player_.bytes[0]=uint8_t(player_.bytes[0]|2u);player_.bytes[9]=uint8_t(player_.bytes[9]+1);player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
    }
    if(st.player_release)source_player_event_release_80042314(player_);
    if(st.ended){
        set_story_flag(uint16_t(0x380u+6u),true);   // 0x8001D9F0: 0x386
        // 0x801028D0(1): stage 5 area 1 again at (1024,-1,7136) heading 2048 (CANDIDATE: a same-area
        // transition stands in for the loader).
        // The original reload clears the object pools (tanks, riders, key, bullets); the same-area
        // transition here does not, so release them first (CANDIDATE stand-in for the loader).
        // The fade tables 0x80097A44.. and the fade work 0x80098A68 are EXE globals the reload
        // leaves alone; the native transition drops them with the area, so carry them across
        // (without them the S11 game over's fades 11 / 2 / 10 returned NeedsProfile: run13j).
        if(st.area_request){
            release_st03_objects();
            const auto fade_profile=source_fade_profile_;const auto fade_context=source_fade_context_;
            const auto fade_intents=source_fade_intents_;const auto fade_callback=source_fade_callback_;
            const auto fade_hold=source_fade_endpoint_hold_;
            if(transition_to_area(*st.area_request,{kSt05Event6Arrival[0],kSt05Event6Arrival[1],kSt05Event6Arrival[2]},2048)){
                source_fade_profile_=fade_profile;source_fade_context_=fade_context;source_fade_intents_=fade_intents;
                source_fade_callback_=fade_callback;source_fade_endpoint_hold_=fade_hold;
            }
        }
        // State 6 step 2: 0x80031498 allocates the mech (large actor, family 0x40 class 0 v0) at
        // kSt05MechPos. It is created on the next object update, after main swaps in EBD 01c.
        if(st.create_mech)st05_mech_pending_=true;
    }
}
void RuntimeSession::update_st05_event14(const RuntimeInputFrame& in){
    // S9: event 0x0E (0x80103A58) scene 1 and its tasks (source_st05_s9.h).
    auto& ev=st03_event8_;
    if(!st05_event14_profile_){ev.active=false;return;}
    St05Event14Inputs e;
    if(ev.state==0){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}
    e.subphase_2=!source_fade_callback_.running&&!source_fade_intents_.count;   // CANDIDATE, as event 8
    e.window_open=dialogue_.active;e.window_talking=dialogue_.active;   // CANDIDATE: 0x00200000 as "a window is open"
    e.player_anim_ended=int8_t(player_.bytes[0xA7])<0;
    e.window_bit31=dialogue_.active;   // CANDIDATE
    e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    St05Event14Flags f;
    f.get=[&](uint16_t n){return story_flag(n);};
    f.set=[&](uint16_t n,bool v){set_story_flag(n,v);};
    const auto st=step_st05_event14(ev,st05_event14_tasks_,*st05_event14_profile_,e,f);
    if(st.scene_unported){ev.active=false;return;}
    if(st.camera_reset_8001e6c0){}   // 0x8001E6C0(0, 0, 0): the shared camera reset is not applied here (CANDIDATE)
    if(st.player){
        const auto& p=*st.player;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(p.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(p.position[a]));}
        wr16w(player_,0x440,0);wr16w(player_,0x444,0);
        if(p.walk){player_.bytes[8]=3;player_.bytes[9]=1;player_.bytes[0x448]=48;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);}
        if(p.heading)wr16w(player_,0x442,*p.heading);
    }
    if(st.player_hold_pose){   // scene 2: +8 = 3, +9 = 1, +0xBD |= 0x10, targets = pose
        player_.bytes[8]=3;player_.bytes[9]=1;player_.bytes[0xBD]=uint8_t(player_.bytes[0xBD]|0x10u);
        for(size_t k=0;k<16;++k)player_.bytes[0x428+k]=player_.bytes[0x1C+k];
        for(size_t k=0;k<8;++k){player_.bytes[0x438+k]=player_.bytes[0x14+k];player_.bytes[0x440+k]=player_.bytes[0x54+k];}
    }
    if(st.player_anim_448)player_.bytes[0x448]=*st.player_anim_448;
    if(st.player_heading_add)wr16w(player_,0x442,uint16_t((rd16w(player_,0x442)+uint16_t(*st.player_heading_add))&0xFFFu));
    // st.player_move_8002ff34 (0x8002FF34(player, n, 0, 0)) is not applied (CANDIDATE: untraced, as S9 ST03).
    if(st.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*st.sound_8001a008,0,0);
    for(uint8_t m=0;m<st.message_count;++m){
        if(dialogue_.active)break;
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),st.messages[m]});}catch(const std::exception&){}
    }
    if(st.skipped&&dialogue_.active)stop_dialogue();
    // Scene-object writes (*(0x80138038 + 4 * i)), before a release / respawn in the same tick.
    const int16_t px=rds16w(player_,0x14),pz=rds16w(player_,0x18);
    for(size_t i=0;i<st.objects.size()&&i<st03_objects_.size();++i){
        auto& o=st03_objects_[i];const auto& w=st.objects[i];
        if(!o.w.live)continue;
        if(w.state_09){o.w.state_09=*w.state_09;o.w.sub_0a=0;o.w.byte_0b=0;
            if(st05_roll_v3_[i]){st05_roll_v3_[i]->behaviour_09=*w.state_09;st05_roll_v3_[i]->sub_0a=0;}}
        if(w.sub_0a)o.w.sub_0a=*w.sub_0a;
        if(w.word_0c){o.w.byte_0c=uint8_t(*w.word_0c);o.w.byte_0d=uint8_t(*w.word_0c>>8);}
        o.byte_0f=uint8_t((o.byte_0f|w.byte_0f_or)&w.byte_0f_and);
        if(w.heading_56)o.w.rot_54[1]=*w.heading_56;
        if(w.copy_pose_from&&*w.copy_pose_from<st03_objects_.size()&&st03_objects_[*w.copy_pose_from].w.live){
            const auto& src=st03_objects_[*w.copy_pose_from].w;
            o.w.raw_14=src.raw_14;o.w.fixed_1c=src.fixed_1c;
            o.w.raw_14[1]=int16_t(o.w.raw_14[1]-396);o.w.fixed_1c[1]=int32_t(uint32_t(uint16_t(o.w.raw_14[1]))<<16);
            if(const auto h=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],px,pz,actor_angle_steps_))o.w.rot_54[1]=uint16_t(*h&0xFFF);
        }
    }
    for(size_t i=0;i<st03_objects_.size();++i)if(st.release_slots&(1u<<i)){st03_objects_[i]={};st03_object_current_[i]=nullptr;st05_roll_v3_[i].reset();st05_riders_[i].reset();st05_tanks_[i].reset();}   // 0x80105F2C(i)
    if(st.release_set)release_st03_objects();   // 0x80105D08
    if(st.spawn_set){st03_area1_object_set_=*st.spawn_set;spawn_st03_object_set(*st.spawn_set);}   // 0x80105C18
    if(st.player_release)source_player_event_release_80042314(player_);
    if(st.ended)set_story_flag(uint16_t(0x380u+14u),true);   // 0x8001D9F0: 0x380 + event (m3_29: +0x38E)
}
void RuntimeSession::update_st05_roll_v3(size_t i){
    // S9: ST05 Roll class 5 v3 (0x8010FE10, source_st05_s9.h).
    auto& o=st03_objects_[i];auto& r=*st05_roll_v3_[i];auto& t=st03_object_ticks_[i];
    St05RollV3Inputs in;
    in.anim_ended=!st03_object_current_[i]||int8_t(st03_object_cursor_[i].opaque_a7)<0;
    in.window_talking=dialogue_.active;   // CANDIDATE, as above
    const auto h=source_heading_80031198(o.w.raw_14[0],o.w.raw_14[2],rds16w(player_,0x14),rds16w(player_,0x18),actor_angle_steps_);
    if(h){in.turn_to_player=class20_03_turn_step(uint16_t(*h),o.w.rot_54[1],int16_t(r.step_64));
          in.head_turn_to_player=class20_03_turn_step(uint16_t(*h),uint16_t((o.w.rot_54[1]+uint16_t(r.head_352))&0xFFFu),int16_t(r.step_64));}
    const auto k=step_st05_roll_v3(r,in);
    if(k.flag_set)set_story_flag(*k.flag_set,true);
    if(k.heading_add)o.w.rot_54[1]=uint16_t((o.w.rot_54[1]+uint16_t(*k.heading_add))&0xFFFu);
    if(k.released){o={};st05_roll_v3_[i].reset();st03_object_current_[i]=nullptr;return;}
    t.checkable=true;   // 0x8002C8CC / 0x80051B68
    if(k.anim_request)t.anim_request=k.anim_request;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        o.w.pose_ac=*t.anim_request;
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& rr=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],rr.data(),rr.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
void RuntimeSession::update_st05_event5(const RuntimeInputFrame& in){
    auto& ev=st03_event8_;const auto& p=*st05_event5_profile_;
    St05Event5Inputs e;
    if(ev.state==1){const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);e.player_ready=ready&&*ready;}   // 0x80101480 only
    e.window_open=dialogue_.active;e.cd_busy=false;e.start_pressed=(in.pressed_psx_mask&0x0008u)!=0;
    e.flag_641=story_flag(0x641);
    e.tron_live=st05_tron_slot_&&st03_objects_[*st05_tron_slot_].w.live;
    const auto st=step_st05_event5_80101420(ev,p,e);
    const auto& step=st.base;
    if(st.player_hold){
        player_.bytes[8]=3;player_.bytes[9]=0;player_.bytes[0x448]=48;
        for(size_t k=0;k<8;++k){player_.bytes[0x438+k]=player_.bytes[0x14+k];player_.bytes[0x440+k]=player_.bytes[0x54+k];}   // CANDIDATE (see the dog's lock)
        for(size_t k=0;k<16;++k)player_.bytes[0x428+k]=player_.bytes[0x1C+k];
    }
    if(st.player_targets){
        const auto& t=*st.player_targets;
        for(size_t a=0;a<3;++a){wr32w(player_,0x428+a*4,int32_t(uint32_t(uint16_t(t.position[a]))<<16));wr16w(player_,0x438+a*2,uint16_t(t.position[a]));}
        if(t.heading)wr16w(player_,0x442,*t.heading);
    }
    if(step.player_anim_448)player_.bytes[0x448]=*step.player_anim_448;
    if(step.player_heading_442)wr16w(player_,0x442,*step.player_heading_442);
    if(st.player_toggle)player_.bytes[0]=uint8_t(player_.bytes[0]^2u);
    if(step.player_show)player_.bytes[0]=uint8_t(player_.bytes[0]|2u);
    const auto tron=[&]()->St03Npc*{return st05_tron_slot_&&st03_objects_[*st05_tron_slot_].w.live?&st03_objects_[*st05_tron_slot_]:nullptr;};
    const auto dog=[&]()->St03Npc*{return st05_dog_slot_&&st03_objects_[*st05_dog_slot_].w.live?&st03_objects_[*st05_dog_slot_]:nullptr;};
    if(st.dog_state&&dog()){auto& d=*st05_dogs_[*st05_dog_slot_];d.state_08=*st.dog_state;d.step_09=0;d.count_0f=0;}
    if(st.tron_state&&tron()){auto& t=*st05_pole_trons_[*st05_tron_slot_];t.state_08=*st.tron_state;t.count_0f=0;
        if(*st.tron_state==3)t.idx_0d=0;
        if(st.tron_state2_setup){t.idx_0d=9;t.frame_0e=15;}}
    if(auto* o=tron()){
        if(st.tron_z_back)o->w.raw_14[2]=int16_t(o->w.raw_14[2]-64);   // +0x18 only
        if(st.tron_back){o->w.raw_14[0]=int16_t(o->w.raw_14[0]-128);for(size_t c=0;c<3;++c)o->w.fixed_1c[c]=int32_t(uint32_t(uint16_t(o->w.raw_14[c]))<<16);}
        if(st.tron_heading_add)o->w.rot_54[1]=uint16_t((o->w.rot_54[1]+uint16_t(*st.tron_heading_add))&0xFFFu);
        if(st.tron_heading_set)o->w.rot_54[1]=*st.tron_heading_set;
        if(st.tron_sound_273&&int8_t(st03_object_cursor_[*st05_tron_slot_].opaque_a6)==1)(void)enqueue_source_audio_8001a008(source_audio_queue_,273,0,0);
        if(st.heading_to_tron)if(const auto h=source_heading_80031198(rds16w(player_,0x14),rds16w(player_,0x18),o->w.raw_14[0],o->w.raw_14[2],actor_angle_steps_))
            wr16w(player_,0x442,uint16_t(*h&0xFFF));
    }
    if(st.release_tron&&st05_tron_slot_){const size_t s=*st05_tron_slot_;st03_objects_[s]={};st05_pole_trons_[s].reset();st03_object_current_[s]=nullptr;st05_tron_slot_.reset();}
    if(st.release_dog&&st05_dog_slot_){const size_t s=*st05_dog_slot_;st03_objects_[s]={};st05_dogs_[s].reset();st03_object_current_[s]=nullptr;st05_dog_slot_.reset();}
    for(uint8_t m=0;m<step.message_count;++m){
        // 0x8005382C refuses only on 0x80098A58 & 0x400000 (or 0x80098824 != 0); an open
        // slot-0 window is replaced (VERIFIED: oracle m3_24, line 8 opens 90 frames after
        // line 7 and replaces it with no input; G11).
        if(dialogue_.active)stop_dialogue();
        try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),step.messages[m]});}catch(const std::exception&){}
    }
    if(step.skipped&&dialogue_.active)stop_dialogue();
    if(step.sound_8001a008)(void)enqueue_source_audio_8001a008(source_audio_queue_,*step.sound_8001a008,0,0);
    if(st.player_teleport_end){
        // 0x8010159C: targets, pose (+0x1C 16.16 and shorts) at (1848, -1, 4835), heading 100; +9 += 1.
        const std::array<int16_t,3> pos{{1848,-1,4835}};
        for(size_t a=0;a<3;++a){const int32_t f=int32_t(uint32_t(uint16_t(pos[a]))<<16);
            wr32w(player_,0x428+a*4,f);wr32w(player_,0x1C+a*4,f);wr16w(player_,0x438+a*2,uint16_t(pos[a]));wr16w(player_,0x14+a*2,uint16_t(pos[a]));}
        wr16w(player_,0x442,100);wr16w(player_,0x56,100);
        if(st.player_step_09)player_.bytes[9]=uint8_t(player_.bytes[9]+1);
    }
    if(step.player_release)source_player_event_release_80042314(player_);
    // The oracle (2026-12-07, from m3_24) ends event 5 with the event bytes 00 FF: 0x380 + 0xFF.
    if(step.ended)set_story_flag(kSt05Event5EndFlag,true);
    if(step.unsupported_scene)ev.active=false;
    st03_event8_step_=step;
}
void RuntimeSession::update_st06_chaser(size_t i){
    // Event 0x62's Tron (0x80113EA0) / dog (0x801142A8): action +9, walk +0x44 every tick.
    auto& o=st03_objects_[i];auto& c=*st06_chasers_[i];
    St06ChaserInputs in;in.fade_busy=!source_fade_idle();in.window_open=dialogue_.active;in.event_e9=st03_event8_.counters.e9;
    in.anim_a6=int8_t(st03_object_cursor_[i].opaque_a6);
    st03_npc_seed_=st03_npc_seed_*1103515245u+12345u;in.rand=uint16_t((st03_npc_seed_>>16)&0x7FFFu);   // CANDIDATE: local seed
    const auto x=step_st06_chaser(c,in);
    if(x.message&&!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*x.message});}catch(const std::exception&){}
    if(x.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound,0,0);
    if(x.sound2)(void)enqueue_source_audio_8001a008(source_audio_queue_,*x.sound2,0,0);
    if(x.next_record&&st03_event8_.active)st03_event_next_record_8001f158(st03_event8_);
    if(x.teleport){o.w.raw_14=*x.teleport;for(size_t a=0;a<3;++a)o.w.fixed_1c[a]=int32_t(uint32_t(uint16_t((*x.teleport)[a]))<<16);o.w.rot_54[1]=0;}
    if(x.walk&&reference_tables_){
        const auto d=reference_player_motion_delta(*reference_tables_,o.w.rot_54[1],x.walk,0,0);
        const std::array<int32_t,3> dv{{d.dx_fixed,d.dy_fixed,d.dz_fixed}};
        for(size_t a=0;a<3;++a){o.w.fixed_1c[a]=int32_t(uint32_t(o.w.fixed_1c[a])+uint32_t(dv[a]));o.w.raw_14[a]=reference_fixed_to_short_80030150(o.w.fixed_1c[a]);}
    }
    if(x.released){o={};st06_chasers_[i].reset();st03_object_current_[i]=nullptr;return;}
    // Request 2 from the init (0x800322A8(work, 2, 0)), then 0x80032488.
    auto& t=st03_object_ticks_[i];const auto& bank=st03_object_models_[i].bank;
    if(!st03_object_current_[i]&&bank){o.w.pose_ac=2;st03_object_current_[i]=find_actor_animation_request(*bank,2);
        if(st03_object_current_[i])(void)actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),st03_object_current_[i]->sequence.records.size());}
    else if(st03_object_current_[i]){const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;}
    t.anim_advance=true;
}
void RuntimeSession::update_st09_trapped_man(size_t i){
    // 0x80107E54 (state 1) around action 0 (0x801080B8): previous request,
    // the action, then 0x800322A8 on a changed request else 0x80032488;
    // 0x80051B68(work, 3, -1, 0) makes him a talk candidate (kind 3 joins
    // the kind-1 list: CANDIDATE).
    auto& o=st03_objects_[i];auto& man=*st09_trapped_[i];auto& t=st03_object_ticks_[i];
    const uint8_t before=man.request_ac;
    St09TrappedManInputs in;
    if(st03_event8_profile_&&st03_event8_profile_->st09_trapped_man_box)in.box=*st03_event8_profile_->st09_trapped_man_box;
    in.player_x=rds16w(player_,0x14);in.player_z=rds16w(player_,0x18);
    in.enemies=field_enemies_;
    in.player_targets_me=player_check_npc_&&*player_check_npc_==i;
    in.window_open=dialogue_.active;
    auto& mt=st09_trapped_ticks_[i];
    St09TrappedManWorldInputs wi;wi.action0=in;
    wi.frame_a4=st03_object_cursor_[i].frame_a4;wi.anim_a6=st03_object_cursor_[i].opaque_a6;
    wi.refs=reference_tables_?&*reference_tables_:nullptr;wi.angle_steps=actor_angle_steps_;
    const auto ws=step_st09_trapped_man_80107e54(man,o,wi);
    mt=ws.action0;
    if(mt.clear_player_target)player_check_npc_.reset();
    for(const auto f:mt.flag_clears)if(f)set_story_flag(f,false);
    if(ws.flag_set)set_story_flag(*ws.flag_set,true);
    if(ws.sound)(void)enqueue_source_audio_8001a008(source_audio_queue_,*ws.sound,0,0);
    if(ws.talk){   // 0x80063BC8 + the talk runner (slot 0)
        st03_talk_active_=true;
        if(!dialogue_.active)try{if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*ws.talk});}
            catch(const std::exception&){}
    }
    if(ws.released){st03_objects_[i]={};st09_trapped_[i].reset();st03_object_current_[i]=nullptr;return;}   // 0x80031824
    if(man.heading_56){o.w.rot_54[1]=*man.heading_56;}
    if(mt.message&&!dialogue_.active)try{
        if(map_area_index_<message_banks_->size())start_source_tutorial_dialogue({uint16_t(map_area_index_),*mt.message});
    }catch(const std::exception&){}
    t.checkable=true;   // 0x80051B68 kind 3, every tick (only action 0 reads +0x184)
    const bool changed=man.request_ac!=before||(mt.request&&!st03_object_current_[i]);
    if(changed)t.anim_request=man.request_ac;
    t.anim_advance=!t.anim_request;
    const auto& bank=st03_object_models_[i].bank;
    if(t.anim_request){
        st03_object_current_[i]=bank?find_actor_animation_request(*bank,*t.anim_request):nullptr;
        if(st03_object_current_[i]&&actor_sequence_reset(st03_object_cursor_[i],st03_object_current_[i]->sequence.records.data(),
            st03_object_current_[i]->sequence.records.size())!=ActorSequenceStatus::SourceBackedPartial)st03_object_current_[i]=nullptr;
    }
    else if(st03_object_current_[i]){
        const auto& r=st03_object_current_[i]->sequence.records;
        if(actor_sequence_step(st03_object_cursor_[i],r.data(),r.size()).status!=ActorSequenceStatus::SourceBackedPartial)
            st03_object_current_[i]=nullptr;
    }
}
size_t RuntimeSession::source_st03_object_draws(SceneDraws& out) const noexcept {
    size_t n=0;
    for(size_t i=0;i<st03_objects_.size();++i){
        const auto& o=st03_objects_[i];const auto& m=st03_object_models_[i];
        if(!o.w.live||!(o.w.flags_00&2u)||!m.mesh)continue;
        if(st03_static_pose_[i]){
            auto mx=build_st02_event4_actor_matrices(*m.mesh,*st03_static_pose_[i],o.w);
            if(mx.part_count)out[n++]={uint8_t(i),m.mesh.get(),mx};
            continue;
        }
        if(!m.bank||!st03_object_current_[i])continue;
        const auto* pose=select_st02_event4_actor_pose(*m.bank,o.w.pose_ac,st03_object_cursor_[i]);
        if(!pose)continue;
        auto mx=build_st02_event4_actor_matrices(*m.mesh,*pose,o.w);
        if(!mx.part_count)continue;
        out[n++]={uint8_t(i),m.mesh.get(),mx};
    }
    if (stage_==5) {
        auto emit=[&](uint8_t slot,const St02ActorModel& model,const ActorPoseResource* pose,
                      std::array<int16_t,3> pos,uint16_t yaw,uint16_t pitch=0,const St05Rider* rider=nullptr) {
            if (!model.mesh || !pose || n>=out.size()) return;
            St02EventActorWork w{};
            w.raw_14=pos; w.rot_54[1]=yaw;
            if (&model==&st05_key_model_) {
                w.rot_54[1]=0; // key uses YXZ instead of the actor XYZ
                w.rot_54[0]=pitch; w.rot_54[2]=st05_key_->k.roll;
            }
            w.word_158=0x02000200; w.word_15c=0x200;
            auto mx=build_st02_event4_actor_matrices(*model.mesh,*pose,w);
            if (&model==&st05_key_model_ && mx.part_count) {
                auto& m=mx.world[0];
                m=player_pose_mul(player_pose_rotation_xyz(0,yaw,0),m);
                m.m[3]=pos[0]; m.m[7]=pos[1]; m.m[11]=pos[2];
            }
            // 0x80111898 pivots joints 3 and 5 in root space, leaving the
            // joint origins where the pose placed them. CANDIDATE float bridge.
            if (rider && mx.part_count>5) {
                auto root=player_pose_mul(player_pose_rotation_xyz(0,yaw,0),
                    player_pose_rotation_xyz(pose->rotations[0][0],pose->rotations[0][1],pose->rotations[0][2]));
                auto inverse=root;
                for (size_t i=0;i<3;++i) for (size_t j=0;j<3;++j) inverse.m[i*4+j]=root.m[j*4+i];
                for (size_t i=0;i<2;++i) if (rider->arm_pitch[i]) {
                    auto& joint=mx.world[3+i*2];
                    const auto rotation=player_pose_mul(root,player_pose_rotation_xyz(rider->arm_pitch[i],0,0));
                    const auto aimed=player_pose_mul(rotation,player_pose_mul(inverse,joint));
                    for (size_t row=0;row<3;++row) for (size_t c=0;c<3;++c)
                        joint.m[row*4+c]=aimed.m[row*4+c];
                }
            }
            if (mx.part_count) out[n++]={slot,model.mesh.get(),mx};
        };
        for (size_t i=0;i<st05_riders_.size();++i) {
            const auto& rr=st05_riders_[i];
            if (!rr || rr->r.gone) continue;
            const auto& model=st05_rider_models_[rr->r.index_03];
            emit(uint8_t(i),model,rr->rider.pose(model),rr->pos,rr->r.heading,0,&rr->r);
            if (rr->r.hop>0)
                emit(uint8_t(i),st05_hop_model_,rr->hop.pose(st05_hop_model_),rr->hop_pos,rr->r.heading);
        }
        if (st05_key_ && st05_key_->live && st05_key_->k.drawn)
            emit(0,st05_key_model_,&st05_key_rest_,st05_key_->pos,st05_key_->k.heading,st05_key_->k.pitch);
    }
    return n;
}
size_t RuntimeSession::source_st02_event4_draws(std::array<St02ActorDraw,5>& out) const noexcept {
    size_t n=0;
    for(size_t i=0;i<source_st02_actors_.size();++i){
        const auto& w=source_st02_actors_[i];const auto& m=source_st02_models_[i];
        if(!w.live||!(w.flags_00&2u)||!m.mesh||!m.bank||!source_st02_sequence_.current[i])continue;
        const auto* pose=select_st02_event4_actor_pose(*m.bank,i<3?w.pose_ac:uint8_t(0),source_st02_sequence_.cursor[i]);
        if(!pose)continue;
        auto mx=build_st02_event4_actor_matrices(*m.mesh,*pose,w);
        if(!mx.part_count)continue;
        out[n++]={uint8_t(i),m.mesh.get(),mx};
    }
    return n;
}
std::optional<SourceEventHandoffTransitionIntent> RuntimeSession::source_post_win_transition() const noexcept {
    const auto& h=source_post_win_handoff_;
    if(!h||h->stage!=stage_)return std::nullopt;   // another stage: source_stage_request()
    SourceEventHandoffTransitionIntent t;
    t.source_function=h->event_cut()?0x801002C8u:0x80102058u;t.source_generation=source_post_win_generation_;
    t.raw=h->raw;t.known.fill(1);
    t.spawn={{0,0,0}};t.source_stage=h->stage;t.destination_area=h->area;
    return t;
}
std::optional<SourceStageRequest> RuntimeSession::source_stage_request() const noexcept {
    // A door / exit request (types 1 and 8) to another stage.
    if(source_exit_request_){
        const auto& q=*source_exit_request_;
        if(q.raw[22]!=stage_&&!(q.raw[20]==2&&source_leave_fade_==1)){
            std::array<uint8_t,18> lanes{};
            for(size_t i=0;i<lanes.size();++i)lanes[i]=q.raw[8+i];
            return source_stage_request_from_lanes(lanes,0x80050C2Cu,source_door_generation_);
        }
    }
    const auto& h=source_post_win_handoff_;
    if(!h||h->stage==stage_)return std::nullopt;
    return source_stage_request_from_lanes(h->raw,source_post_win_.event==4?0x80101CC0u:
        source_post_win_.event==2?0x8010194Cu:0x80102058u,source_post_win_generation_);
}
SourceStageCarry RuntimeSession::make_stage_carry() const {
    SourceStageCarry c;
    c.story_flags=story_flags_;c.hp=hp_;c.hp_max=hp_max_;c.frames=frame_counter_;c.stats_selector=source_stats_selector_;
    c.player_00=player_.bytes[0];c.player_06=player_.bytes[6];c.money_800c1b2c=source_money_800c1b2c_;
    return c;
}
bool RuntimeSession::apply_stage_load(const SourceStageCarry& carry,const SourceStageArrival& arrival) {
    if(arrival.stage!=stage_||(arrival.area!=map_area_index_&&!has_registered_area(arrival.area)))return false;
    const RuntimeVec3i spawn{arrival.position[0],arrival.position[1],arrival.position[2]};
    if(arrival.area!=map_area_index_&&!transition_to_area(arrival.area,spawn,arrival.heading))return false;
    reset_player(spawn,arrival.heading,carry.hp,carry.hp_max);
    // The player work persists across a stage load (no 0x8003BE6C re-init):
    // ST02 event 4's hand-off sets +0 |= 1 before the release, and the oracle
    // shows +0 = 1 at ST03 control. Without bit 0 the event release 0x80042314
    // never returns the player to state 1 (ST03 event 8 left it in state 3:
    // no floor step-down, door 3's query missed at y -129).
    player_.bytes[0]=carry.player_00;player_.bytes[6]=carry.player_06;
    // The stage loader 0x8001F23C clears the stage-local flags 0x600..0x7FF
    // (0x8001D928) before the new stage's set-up runs.
    auto flags=carry.story_flags;
    source_stage_flag_clear_8001d928(flags,carry.byte_800c1b92);
    for(uint16_t bit=0;bit<kL3StoryFlagBytes*8u;++bit)
        if(flags[bit>>3u]&(1u<<(bit&7u)))set_story_flag(bit,true);
    frame_counter_=carry.frames;source_stats_selector_=carry.stats_selector;
    if(carry.money_800c1b2c)source_money_800c1b2c_=*carry.money_800c1b2c;
    update_gameplay_camera_target();camera_.current=camera_.target;
    return true;
}
bool RuntimeSession::can_commit_source_post_win_transition() const noexcept {
    const auto intent=source_post_win_transition();
    if(!intent||intent->destination_area==map_area_index_||!registered_area(intent->destination_area))return false;
    if(source_post_win_handoff_->event_cut())return true;
    auto player=player_;SourceEventPlayerKnown known{};known.fill(1);
    return apply_source_handoff_spawn_80015ee8(*intent,intent->source_generation,player,known,true);
}
bool RuntimeSession::commit_source_post_win_transition() {
    if(!can_commit_source_post_win_transition())return false;
    const auto intent=*source_post_win_transition();
    if(source_post_win_handoff_->event_cut()){
        // 0x8001F408 skips the player spawn, music and camera set-up when
        // 356C = 0xFF; the area's set-up routine still runs. The player and
        // the global fade work are untouched.
        const auto player=player_;
        const auto fade_profile=source_fade_profile_;const auto fade_context=source_fade_context_;
        const auto fade_intents=source_fade_intents_;const auto fade_callback=source_fade_callback_;
        const auto fade_hold=source_fade_endpoint_hold_;
        const RuntimeVec3i at{rds16w(player,0x14),rds16w(player,0x16),rds16w(player,0x18)};
        if(!transition_to_area(intent.destination_area,at,rd16w(player,0x56)))return false;
        source_fade_profile_=fade_profile;source_fade_context_=fade_context;source_fade_intents_=fade_intents;
        source_fade_callback_=fade_callback;source_fade_endpoint_hold_=fade_hold;
        player_=player;
        sync_primary_position_from_fixed();
        source_post_win_handoff_.reset();
        return true;
    }
    auto prepared=player_;SourceEventPlayerKnown known{};known.fill(1);
    // Loader spawn 80015EE8 (argument6 = 1 for a new area).
    if(!apply_source_handoff_spawn_80015ee8(intent,intent.source_generation,prepared,known,true))return false;
    // The destination's init prefix 0x8010038C (area 4: hide, +8 = 0, flag 0x605).
    auto flags=source_event_flags_;   // applied below through set_story_flag
    const auto prefix=apply_source_st00_area_event_prefix(0,int8_t(intent.destination_area),flags,prepared);
    if(!prefix.committed)return false;
    const RuntimeVec3i spawn{rds16w(prepared,0x14),rds16w(prepared,0x16),rds16w(prepared,0x18)};
    // The fade work 0x80098A68 is global: event 3's fade-out stays on screen
    // through the load until event 2's fade-in.
    const auto fade_profile=source_fade_profile_;const auto fade_context=source_fade_context_;
    const auto fade_intents=source_fade_intents_;const auto fade_callback=source_fade_callback_;
    const auto fade_hold=source_fade_endpoint_hold_;
    const uint8_t arrival_fade=source_post_win_handoff_->raw[16];   // 0x800C3570
    if(!transition_to_area(intent.destination_area,spawn,rd16w(prepared,0x56)))return false;
    source_fade_profile_=fade_profile;source_fade_context_=fade_context;source_fade_intents_=fade_intents;
    source_fade_callback_=fade_callback;source_fade_endpoint_hold_=fade_hold;
    // Phase 3 subphase 0 of the new area: fade 0x3570 unless 0xFF (ST00
    // events 3/2 store 0xFF; ST06 event 0x0D stores 2).
    if(arrival_fade!=0xFF)(void)start_source_fade_80017c30(arrival_fade);
    player_=prepared;
    if(intent.destination_area==4)set_story_flag(0x605,true);   // the prefix's 0x8001DA8C
    sync_primary_position_from_fixed();
    player_contact_={};
    update_gameplay_camera_target();camera_.current=camera_.target;
    source_post_win_handoff_.reset();   // the loader clears 356C
    return true;
}
void RuntimeSession::update_source_fade_type21() noexcept {
    source_fade_bands_=nullptr;
    if(!source_fade_type21_.step)return;
    const auto f=step_source_fade_type21(source_fade_type21_);
    source_fade_bands_=f.rows;
    auto& w=source_fade_context_.work_80098a68;
    if(f.black){hold_source_fade_black(source_fade_context_);w.raw[10]=w.raw[11]=0xFF;}   // busy stays 0xFFFF
    if(f.done){w.raw[10]=w.raw[11]=0;source_fade_type21_={};source_leave_fade_=2;}
}
void RuntimeSession::update_source_door_event0(){
    auto& e=source_door_event0_;
    if(!e.active||!reference_tables_)return;
    ++e.frames;
    const auto lane16=[&](size_t at){return int16_t(uint16_t(e.lanes[at]|(uint16_t(e.lanes[at+1])<<8)));};
    // ST00 poll: stage 0x800C1B60 is 0 while event 0 runs from it.
    constexpr uint8_t stage=0;
    if(e.phase==0){
        // 0x80048620: player +6 |= 3, 0x8002EE90(8,128), then 0x80042238.
        if(e.substate==0){player_.bytes[6]=uint8_t(player_.bytes[6]|3u);e.last_sound=8;e.substate=1;}
        const auto ready=source_player_event_ready_80042238(player_,source_event_byte_800c1b93_);
        if(!ready||!*ready)return;
        // 0x800BC7F0 camera script by door heading and event +0xA4 = 0x8008A9F4
        // are camera/command owners (0x8001EC0C), not ported.
        e.substate=0;e.phase=1;return;
    }
    if(e.phase==2){
        // 0x80048A40.
        source_player_event_release_80042314(player_);
        player_.bytes[8]=0;player_.bytes[9]=0;player_.bytes[10]=0;player_.bytes[11]=0;
        set_story_flag(0x7B3,false);e.active=false;
        source_door_request_.reset();
        // 0x8001D990 after the event ends: flag 0x380 + event id.
        set_story_flag(0x380,true);
        return;
    }
    const auto targets=[&](int16_t x,int16_t y,int16_t z,uint16_t heading){
        // 0x80048754 / 0x80048898: player state 3 substate 1 toward the target.
        const auto& trig=reference_tables_->trig[heading&0x0FFFu];
        const int16_t tx=int16_t(uint16_t(int32_t(x)+((int32_t(trig.sin_q12)*64)>>12)));
        const int16_t tz=int16_t(uint16_t(int32_t(z)+((int32_t(trig.cos_q12)*64)>>12)));
        player_.bytes[8]=3;player_.bytes[9]=1;
        wr16w(player_,0x438,uint16_t(tx));wr16w(player_,0x43A,uint16_t(y));wr16w(player_,0x43C,uint16_t(tz));
        wr16w(player_,0x440,0);wr16w(player_,0x442,heading);wr16w(player_,0x444,0);player_.bytes[0x448]=48;
        wr32w(player_,0x428,int32_t(uint32_t(int32_t(tx))<<16));wr32w(player_,0x42C,int32_t(uint32_t(int32_t(y))<<16));
        wr32w(player_,0x430,int32_t(uint32_t(int32_t(tz))<<16));
        ++e.camera_requests;
    };
    switch(e.substate){
        case 0:targets(lane16(0),rds16w(player_,0x16),lane16(4),uint16_t(lane16(16)));++e.substate;break;
        case 1:case 9:++e.substate;set_story_flag(0x7B1,true);break;
        case 2:case 10:if(!story_flag(0x7B2)){++player_.bytes[9];if(e.substate==2)e.walk_state=0;++e.substate;}break;
        case 3:case 11:source_event0_forced_walk_80048a9c(e,player_,stage);break;
        case 4:case 12:set_story_flag(0x7B1,false);++e.substate;break;
        case 5:if(!story_flag(0x7B2)){
            e.status_356c=1;e.lanes[25]=10;e.lanes[24]=2;++e.substate;
            // Phase 3 subphase 3 sees 356C = 1: fade 0x3571 (10 here); subphase
            // 4 waits for 0x80098A72 == 0 before the load is offered.
            source_leave_fade_=start_source_fade_80017c30(e.lanes[25]).pending_scheduler_intent?1:2;
        }break;
        case 6:
            if(e.status_356c==1&&source_leave_fade_==1&&source_fade_idle())source_leave_fade_=2;
            if(e.status_356c==2)++e.substate;
            break;
        case 7:if(!story_flag(0x7B2)){e.status_356c=3;++e.substate;}break;
        case 8:if(e.status_356c==0){targets(lane16(8),int16_t(lane16(10)-1),lane16(12),uint16_t(lane16(18)));++e.substate;}break;
        case 13:if(!story_flag(0x7B2)){set_story_flag(0x7B0,false);set_story_flag(0x7B3,true);e.phase=2;e.substate=0;}break;
        default:break;
    }
    // 0x8001EC0C (command interpreter) is not ported; 0x8001F070 counts.
    ++e.counter;
}
std::optional<int16_t> RuntimeSession::player_packed_cell() const {
    // 0x80048C60 over the player position +0x14/+0x18.
    const auto cell=runtime_map_find_cell(*map_,map_area_index_,rds16w(player_,0x14),rds16w(player_,0x18));
    if(!cell)return int16_t(0);
    return cell->packed_cell;
}
void RuntimeSession::write_idx_descriptor(uint16_t idx,uint16_t descriptor){
    if(idx>=map_->idx.size()||map_->idx[idx].descriptor_index==descriptor)return;
    if(!door_map_||door_map_.get()!=map_.get()){
        // The shared original stays alive for references taken before the swap.
        door_map_source_=map_;door_map_=std::make_shared<RuntimeMap>(*map_);map_=door_map_;
    }
    door_map_->idx[idx].descriptor_index=descriptor;
    ++idx_descriptor_generation_;
}
// ST00 door object per-frame entry 0x8011216C (pointer-called; ~136k oracle calls in the
// function-coverage audit): state routine from table 0x8011C928 by +8; in state 0x0A it
// writes the object's descriptor (+0x30) to its IDX row (0x8015C008 + 12 * (+0x44)) - the
// closed/open swap below; it tests flags 0x606 and 0x7B0 and projects the player
// (0x800B51C4) against the door through the GTE. Ported in part (CANDIDATE spawn, see below).
void RuntimeSession::update_source_door_objects(){
    const bool f7b1=story_flag(0x7B1);
    // CANDIDATE: the area object list that spawns 0x801124B0 is not cooked.
    // A door object is assumed for the player's cell when 0x7B1 is raised
    // there, one of the area's door aux records (0x80050C2C hw4/hw6) lies in
    // that cell, and its descriptor has a 0x1000 closed/open pair.
    const auto cell=player_packed_cell();
    if(f7b1&&cell&&*cell>0){
        bool known=false;for(const auto& o:source_door_objects_)known|=o.idx_index==uint16_t(*cell);
        bool door_record=false;
        for(const auto& r:area_.flow.aux.records){
            if(r.halfwords[0]==-1)break;
            const auto at=runtime_map_find_cell(*map_,map_area_index_,r.halfwords[4],r.halfwords[6]);
            door_record|=at&&at->packed_cell==*cell;
        }
        if(!known&&door_record)
            if(const auto o=source_door_object_init_801124b0(*map_,uint16_t(*cell)))source_door_objects_.push_back(*o);
    }
    for(auto& o:source_door_objects_){
        const auto step=source_door_object_step(o,story_flag(0x7B0),story_flag(0x7B1),cell,*map_);
        if(step.flag_7b1)set_story_flag(0x7B1,*step.flag_7b1);
        if(step.flag_7b2)set_story_flag(0x7B2,*step.flag_7b2);
        if(step.descriptor_write)write_idx_descriptor(o.idx_index,*step.descriptor_write);
    }
}
bool RuntimeSession::bind_source_handoff_display_receipt(const SourceEventHandoffDisplayReceipt& receipt) noexcept {
    if(!receipt.admitted || receipt.native_owner!=this ||
       receipt.source_generation!=source_event_scene_overlay_generation_.value ||
       receipt.completed_function!=0x8002d004u || receipt.first_header!=0x800f7820u ||
       receipt.second_header!=0x800f7830u || receipt.argument5 || receipt.argument6 ||
       !source_event_phase5_resources_.resident_in(area_.ebd))return false;
    source_handoff_display_=receipt;return true;
}
bool RuntimeSession::bind_source_prop_lift_profile(SourcePropLiftProfile profile) noexcept {
    if(!profile.admitted()||!source_event_phase5_profile_||
       !source_event_phase5_resources_.matches(*source_event_phase5_profile_)||
       !source_event_phase5_resources_.resident_in(area_.ebd)||
       profile.ebd_digest()!=source_event_phase5_profile_->ebd_source_digest)return false;
    source_prop_lift_profile_=std::move(profile);return true;
}
SceneE0FirstUpdatePass RuntimeSession::service_diagnostic_scene_e0_updates(const SceneE0Resources& resources,SourceRngService* candidate_rng) noexcept {
    SceneE0FirstUpdatePass out;
    if(!source_event_phase5_profile_||!source_event_phase5_resources_.matches(*source_event_phase5_profile_)||
        !source_event_phase5_resources_.resident_in(area_.ebd)||!resources.resident_in(area_.ebd)){
        out.status=SceneE0Status::NeedsResourceOwnership;return out;
    }
    // Validate the live roster on every sweep, including sweeps without an
    // auxiliary release. An unsupported unchecked producer revokes the bound.
    (void)prepare_source_prop_foreign_release(source_prop_foreign_globals_,0x800bf578u,
        source_event_scene_overlay_generation_.value,source_event_phase5_context_.pool_e0);
    const auto& occupied=source_event_phase5_context_.pool_e0.used[0];
    if(!occupied)return out;
    out.status=SceneE0Status::NotScheduled;
    SceneE0UpdateInputs inputs;inputs.references=reference_tables_?&*reference_tables_:nullptr;
    SourcePropLiftCandidateRng candidate;
    if(candidate_rng&&candidate_rng->admitted()&&!source_scene_rng_tape_.admitted()){
        candidate.service=candidate_rng;candidate.update={frame_counter_,frame_counter_,SourceRngUpdatePhase::PropLiftCallback};
        inputs.lift_candidate=&candidate;
    }
    inputs.event_work=source_event_work_?&*source_event_work_:nullptr;inputs.pool=&source_event_phase5_context_.pool_e0;
    inputs.scratch_half_1f800002=source_event_phase6_context_.scratch_half_1f800002;
    inputs.scene_context=&source_event_phase5_context_;
    inputs.uv_frames=scene_e0_uv_frames_;
    SourcePropLiftActorFrameReceipt frame;
    if(inputs.event_work){
        const auto& event=*inputs.event_work;bool pointer_known=true;uint32_t actor_id=0;
        for(size_t k=0;k<4;++k){pointer_known=pointer_known&&event.known[0x24+k];
            actor_id|=uint32_t(event.raw[0x24+k])<<(8*k);}
        if(pointer_known&&actor_id>=0x800c3580u&&(actor_id-0x800c3580u)%1444u==0){
            const auto slot=size_t((actor_id-0x800c3580u)/1444u);
            const auto& actors=source_event_phase5_context_.pool40;
            if(slot<4&&actors.used[0]&&(*actors.used[0]&(0x80000000u>>slot))){
                const auto& actor=actors.slots[slot];uint32_t sequence=0;bool sequence_known=true;
                for(size_t k=0;k<4;++k){sequence_known=sequence_known&&actor.known[152+k];
                    sequence|=uint32_t(actor.raw[152+k])<<(8*k);}
                const auto& payload=area_.ebd.source_payload;
                if(sequence_known&&sequence>=area_.ebd.load_base){
                    const size_t offset=sequence-area_.ebd.load_base;
                    if(offset<=payload.size()&&8<=payload.size()-offset){
                        frame.source_actor=actor_id;frame.sequence_identity=sequence;
                        frame.source_generation=source_event_scene_overlay_generation_.value;
                        frame.frame=payload.data()[offset];frame.admitted=true;
                    }
                }
            }
        }
    }
    inputs.lift.frame=&frame;inputs.lift.source_generation=source_event_scene_overlay_generation_.value;
    if(source_prop_lift_profile_)inputs.lift.curves=&source_prop_lift_profile_->curves();
    for(size_t i=0;i<out.slots.size();++i){auto& result=out.slots[i];
        if((*occupied&(0x80000000u>>i))==0){result.status=SceneE0Status::NotScheduled;continue;}
        inputs.prop_identity=0x800bf118u+uint32_t(i)*80u;
        auto release=prepare_source_prop_foreign_release(source_prop_foreign_globals_,*inputs.prop_identity,
            source_event_scene_overlay_generation_.value,source_event_phase5_context_.pool_e0);
        inputs.prop_release_owner=&release.owner;
        auto& prop=source_event_phase5_context_.pool_e0.slots[i];
        const auto before=prop;
        // Falling-block/slide states draw rand() on the E0 channel (opening).
        SourceRngUpdateTransaction e0_rng;bool e0_rng_open=false;
        if(candidate_rng&&candidate_rng->admitted()&&!source_scene_rng_tape_.admitted()&&prop.known[3]&&prop.known[9]&&
           ((prop.raw[3]==2&&prop.raw[9]==3)||(prop.raw[3]==3&&prop.raw[9]==1)||(prop.raw[3]==4&&prop.raw[9]==1)))
            e0_rng_open=begin_source_rng_update(*candidate_rng,e0_rng,{frame_counter_,frame_counter_,SourceRngUpdatePhase::E0ObjectCallback})==SourceRngStatus::Ready;
        inputs.e0_rng=e0_rng_open?&e0_rng:nullptr;
        result=update_scene_e0_80112b9c(prop,resources,area_.ebd,inputs);
        inputs.e0_rng=nullptr;
        if(e0_rng_open){
            if(result.committed){if(commit_source_rng_update(*candidate_rng,e0_rng)!=SourceRngStatus::Ready){
                prop=before;result.committed=false;result.status=SceneE0Status::NeedsRngOrChildOwner;}}
            else rollback_source_rng_update(e0_rng);
        }
        if(result.foreign_release_committed &&
            !commit_source_prop_foreign_release(source_prop_foreign_globals_,release,true)){
            // Synchronous one-use publication: preserve the entire record if
            // its external owner rejected the transaction.
            prop=before;result.committed=false;result.foreign_release_committed=false;
            result.status=SceneE0Status::NeedsForeignReleaseOwner;
        }
        if(result.committed){if(result.status==SceneE0Status::Initialized)++out.initialized_count;else ++out.updated_count;out.status=result.status;}
        else if(result.status!=SceneE0Status::NotScheduled){++out.held_count;if(out.initialized_count==0&&out.updated_count==0)out.status=result.status;}
    }
    return out;
}
bool RuntimeSession::initialize_source_scene_projection_from_executable_boot(const SourceSceneViewProfile& profile) noexcept {
    return initialize_source_scene_projection_80011f48(source_event_phase6_context_.projection,profile);
}
void RuntimeSession::bind_source_main_loop_half_snapshot_1f800002(uint16_t raw) noexcept {
    source_event_phase6_context_.scratch_half_1f800002=raw;
}
bool RuntimeSession::bind_source_loop_snapshot_replay(const SourceLoopSnapshot& snapshot) noexcept {
    // Installing a measured profile supplies no live boundary or counter.
    if(source_scene_rng_tape_.admitted()||!is_supported_source_loop_snapshot(snapshot)||source_loop_snapshot_admitted_)return false;
    source_loop_snapshot_=snapshot;source_loop_snapshot_status_=SourceLoopSnapshotStatus::NeedsConstructorReceipt;return true;
}
bool RuntimeSession::bind_source_scene_rng_replay(const SourceEventRandomTapeProfile& profile) noexcept {
    if(source_recorded_scene_admitted())return false;
    const auto status=install_source_event_random_tape(source_scene_rng_tape_,profile,SourceEventRandomTapeMode::RecordedOpenBiosScene);
    if(status!=SourceEventRandomTapeStatus::Ready)return false;
    // These checkpoints are from one paired capture. Never combine them with
    // the historical L3LS capture or initialize from a native frame counter.
    source_loop_snapshot_.reset();source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    source_event_phase6_context_.scratch_half_1f800002.reset();
    source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=status;return true;
}
SourceMainLoopPhaseResult RuntimeSession::source_main_loop_recorded_phase_gate() const noexcept {
    if(source_scene_rng_constructor_admitted_&&source_scene_rng_tape_.admitted()){
        const auto& ctor=source_scene_rng_tape_.profile().constructor;
        const std::optional<uint8_t> active=source_event_work_&&source_event_work_->known[0]
            ?std::optional<uint8_t>(source_event_work_->raw[0]):std::nullopt;
        return evaluate_source_main_loop_phase_800155d4(int8_t(ctor.main_phase),int8_t(ctor.subphase),source_event_transition_,active);
    }
    if(!source_loop_snapshot_||!source_loop_snapshot_admitted_)return {};
    const std::optional<uint8_t> active=source_event_work_&&source_event_work_->known[0]
        ?std::optional<uint8_t>(source_event_work_->raw[0]):std::nullopt;
    return evaluate_source_main_loop_phase_800155d4(int8_t(source_loop_snapshot_->main_phase),
        int8_t(source_loop_snapshot_->subphase),source_event_transition_,active);
}
bool RuntimeSession::service_source_main_loop_tail_80011ecc() noexcept {
    return consume_source_main_loop_tail_80011ecc(source_event_phase6_context_.scratch_half_1f800002);
}

void RuntimeSession::bind_source_event_consumers(SourceEventPlayerKnown known,
    SourceEventDriverContext driver,SourceEventDriverIntentQueue intents,
    std::optional<uint8_t> byte) noexcept {
    source_event_player_known_=known;source_event_driver_=driver;
    source_event_driver_intents_=intents;source_event_byte_800c1b93_=byte;
    source_event_consumers_bound_=true;
}
SourceSceneActor40PrefixResult RuntimeSession::service_diagnostic_scene_actor40_prefix(const SourceSceneActor40Resources& resources) noexcept {
    if(!source_event_phase5_resources_.resident_in(area_.ebd)||
       !source_event_phase5_context_.pool40.used[0]||
       !(*source_event_phase5_context_.pool40.used[0]&0x80000000u))return {};
    return initialize_source_scene_actor40_prefix_8010c930(source_event_phase5_context_.pool40.slots[0],resources,area_.ebd);
}
SourceSceneActor40PoseCommit RuntimeSession::service_diagnostic_scene_actor40_initial_pose(const SourceSceneActor40Resources& resources) noexcept {
    if(!source_event_phase5_resources_.resident_in(area_.ebd)||
       !source_event_phase5_context_.pool40.used[0]||
       !(*source_event_phase5_context_.pool40.used[0]&0x80000000u))return {};
    return commit_source_scene_actor40_initial_pose_800322a8(source_event_phase5_context_.pool40.slots[0],resources,area_.ebd,
        reference_tables_?&*reference_tables_:nullptr,source_event_phase6_context_.byte_1f800074);
}
SourceSceneActor40InitializerResult RuntimeSession::service_diagnostic_scene_actor40_initializer(const SourceSceneActor40Resources& resources) noexcept {
    SourceSceneActor40InitializerResult out;
    if(!source_event_consumers_bound_||!source_event_phase5_resources_.resident_in(area_.ebd)||
       !source_event_phase5_context_.pool40.used[0]||
       !(*source_event_phase5_context_.pool40.used[0]&0x80000000u)){
        out.status=SourceSceneActor40InitializerStatus::NeedsResourceOwnership;return out;
    }
    out=initialize_source_scene_actor40_wrapper_8010d824(source_event_phase5_context_.pool40.slots[0],resources,area_.ebd,
        reference_tables_?&*reference_tables_:nullptr,source_event_phase6_context_.byte_1f800074,source_scene_actor40_initializer_globals_);
    if(out.committed&&out.player_mirrors){
        (void)apply_source_scene_actor40_player_mirrors_8010d824(*out.player_mirrors,player_,source_event_player_known_);
        // Exact primary halfword mirrors feed presentation only. Do not synthesize
        // the separately owned fixed16.16 accumulator or player action/yaw fields.
        player_position_={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
    }
    return out;
}
SourceSceneActor40SequenceTick RuntimeSession::service_diagnostic_scene_actor40_sequence(
    const SourceSceneActor40Resources& resources) noexcept {
    SourceSceneActor40SequenceTick out;
    if(!source_event_phase5_resources_.resident_in(area_.ebd)||
       !source_event_phase5_context_.pool40.used[0]||
       !(*source_event_phase5_context_.pool40.used[0]&0x80000000u)){
        out.status=SourceSceneActor40PoseStatus::NeedsResourceOwnership;return out;
    }
    return advance_source_scene_actor40_pose_80032488(source_event_phase5_context_.pool40.slots[0],
        resources,area_.ebd,reference_tables_?&*reference_tables_:nullptr,
        source_event_phase6_context_.byte_1f800074);
}
void RuntimeSession::initialize_source_main_loop_pads_from_executable_boot_800177cc() noexcept {
    l3::initialize_source_main_loop_pads_from_executable_boot(source_main_loop_pads_);
    source_main_loop_pads_bound_=true;source_main_loop_pad_result_={};
}
SourceSceneActor40LaterResult RuntimeSession::service_diagnostic_scene_actor40_update(
    const SourceSceneActor40Resources& resources) noexcept {
    SourceSceneActor40LaterResult out;
    if(!source_event_phase5_resources_.resident_in(area_.ebd)||
       !source_event_phase5_context_.pool40.used[0]||
       !(*source_event_phase5_context_.pool40.used[0]&0x80000000u)){
        out.status=SourceSceneActor40LaterStatus::NeedsResourceOwnership;return out;
    }
    out=update_source_scene_actor40_prefix_8010d824(source_event_phase5_context_.pool40.slots[0],
        resources,area_.ebd,reference_tables_?&*reference_tables_:nullptr,
        source_event_phase6_context_.byte_1f800074,source_event_work_?&*source_event_work_:nullptr,
        &source_event_phase5_context_);
    if(out.committed&&out.audio_cue)
        (void)enqueue_source_audio_8001a008(source_audio_queue_,out.audio_cue->id,
            out.audio_cue->raw_a1,out.audio_cue->raw_a2);
    if(out.committed&&out.pre_presentation_mirrors){
        const auto tail=admit_source_scene_actor40_final_mirrors_8010d824(
            source_event_phase5_context_.pool40.slots[0],resources,area_.ebd,*out.pre_presentation_mirrors);
        out.tail_status=tail.status;
        if(tail.admitted&&tail.player_mirrors){
            out.final_player_mirrors_applied=apply_source_scene_actor40_player_mirrors_8010d824(
                *tail.player_mirrors,player_,source_event_player_known_);
            if(out.final_player_mirrors_applied)
                player_position_={rds16w(player_,0x14),rds16w(player_,0x16),rds16w(player_,0x18)};
        }
    }
    return out;
}
bool RuntimeSession::bind_source_effect_dispatch_profile(SourceEffectDispatchProfile profile) noexcept {
    source_effect_dispatch_lease_.invalidate();
    source_effect_dispatch_profile_=std::move(profile);
    if(!source_event_phase5_profile_)return false;
    return source_effect_dispatch_lease_.bind_overlay_load_80100354(
        *source_effect_dispatch_profile_,*source_event_phase5_profile_,
        source_event_phase5_resources_,area_.ebd,this,source_event_scene_overlay_generation_.value);
}
SourceEffectDispatchBatch RuntimeSession::service_diagnostic_scene_lower_effects(
    const SourceEffectDispatchInputProvider& provider) noexcept {
    if(!source_effect_dispatch_profile_||!source_event_phase5_profile_)return {};
    return tick_source_effect_dispatch_800172f4(source_event_phase5_context_,
        *source_effect_dispatch_profile_,source_effect_dispatch_lease_,
        *source_event_phase5_profile_,source_event_phase5_resources_,area_.ebd,
        this,source_event_scene_overlay_generation_.value,provider);
}
SourceEffectPhase5Batch RuntimeSession::service_diagnostic_scene_effects() noexcept {
    if(!source_event_phase5_resources_.resident_in(area_.ebd)){
        SourceEffectPhase5Batch out;out.status=SourceEffectStatus::InvalidPool;return out;
    }
    return tick_source_phase5_effects_800173b4(source_event_phase5_context_);
}
SourceEffectPhase5Batch RuntimeSession::service_diagnostic_scene_effect_releases() noexcept {
    if(!source_event_phase5_resources_.resident_in(area_.ebd)){
        SourceEffectPhase5Batch out;out.status=SourceEffectStatus::InvalidPool;return out;
    }
    return consume_source_phase5_effect_releases_80031aa4(source_event_phase5_context_);
}
SourceMainLoopPadResult RuntimeSession::service_source_main_loop_digital_pad_adapter(uint16_t held,uint16_t pressed) noexcept {
    if(!source_main_loop_pads_bound_){source_main_loop_pad_result_={};return source_main_loop_pad_result_;}
    auto next=source_main_loop_pads_;
    const uint16_t active_low=uint16_t(~uint16_t(held|pressed));
    bind_source_main_loop_pad_packet(next[0],{{0,0x41,uint8_t(active_low),uint8_t(active_low>>8),0,0,0,0}});
    bind_source_main_loop_pad_packet(next[1],{{255,0,255,255,0,0,0,0}});
    source_main_loop_pad_result_=consume_source_main_loop_pads_80012298(next);
    if(source_main_loop_pad_result_.committed){source_main_loop_pads_=next;
        source_event_phase6_context_.input_800c0c2a=source_main_loop_pad_pressed_800c0c2a(next[0]);}
    return source_main_loop_pad_result_;
}

void RuntimeSession::initialize_source_game_start_flags_80015634() noexcept {
    // 0x80013338 stores selector 1 at the title's New Game; 0x8001326c mirrors it.
    const auto flags=::l3::initialize_source_game_start_flags_80015634(source_stats_selector_?*source_stats_selector_:uint8_t(1));
    for(uint16_t id=0;id<2048u;++id)set_story_flag(id,(flags.values[id>>3u]&(1u<<(id&7u)))!=0);
}
bool RuntimeSession::initialize_fresh_source_event_subset_st00() noexcept {
    if(!source_event_profile_ || source_event_stage_!=0 || map_area_index_!=0)return false;
    // Main phase 0 (0x80015634) and phase 1 sub 0 run before the ST00 load polls event 1.
    auto flags=::l3::initialize_source_game_start_flags_80015634(source_stats_selector_?*source_stats_selector_:uint8_t(1));
    SourceEventWork work;reset_source_event_work_8001d928(work);
    SourceEventPlayerKnown known{};
    initialize_source_event_fresh_player_header_8003be6c(player_,known);
    initialize_source_event_player_fields_8003bee8(player_,known);
    if(!apply_source_st00_area_event_prefix(0,0,flags,player_).committed)return false;
    // Area0 stores all four state bytes and preserves known upper header bits.
    for(size_t i=8;i<12;++i)known[i]=1;
    SourceEventDriverContext driver;SourceEventDriverIntentQueue intents;
    initialize_source_event_driver_fields(driver,intents);
    bind_source_event_consumers(known,driver,intents);
    bind_source_event_state(work,flags,static_cast<int16_t>(hp_),0,
        initialize_source_event_busy_from_executable_boot());
    if(source_event_phase2_package_) {
        const auto& package=*source_event_phase2_package_;
        initialize_source_event_phase2_from_executable_boot(source_event_phase2_context_,source_event_commands_,
            package.boot_descriptors,package.boot_command_records);
        initialize_source_event_phase2_descriptors_80019f0c(source_event_phase2_context_);
        initialize_source_event_command_queue_8001b44c(source_event_commands_);
        source_event_phase2_intents_={};source_event_phase2_intents_.initialized=true;
        source_event_phase2_bound_=true;
        if(source_event_command_package_) {
            source_event_command_context_=source_event_command_package_->cold_context;
            source_event_cd_inputs_={};source_event_command_result_={};
            source_event_cd_mix_intents_={};source_event_cd_mix_intents_.initialized=true;
            source_event_command_bound_=true;
        }
    }
    // Original fresh/stage initialization stores2 at scratch byte1F800001
    // (8001201C,80013440). This is admitted only by this explicit fresh ST00
    // operation, never by area loading or save restore.
    source_fade_endpoint_hold_=2;
    // Source pool resets are explicit fresh lifecycle operations. Native
    // player owns its six source-layout position bytes; this initialization
    // does not establish retail position or camera-update cadence parity.
    initialize_source_event_scene_from_executable_boot_80068000(source_event_phase5_context_);
    initialize_source_event_phase5_pools_8002e88c(source_event_phase5_context_);
    // The area loader (0x8002ED6C) spawns the area's family-C0 records into the
    // reset pool; area 0's single record is the C0/03 palette object.
    for(const auto& record:area_.flow.objects.records)
        if((record.raw[1]&0xE0u)==0xC0u){std::array<uint8_t,20> raw{};
            std::copy(record.raw.begin(),record.raw.begin()+20,raw.begin());
            (void)spawn_source_c0_record_8002ed6c(source_event_phase5_context_.pool_c0,raw);}
    auto camera_known=source_event_player_known_;
    for(size_t i=0x14;i<0x1a;++i)camera_known[i]=1;
    (void)initialize_source_event_phase5_camera_80038674(source_event_phase5_context_,player_,camera_known);
    if(source_event_phase5_profile_)
        (void)initialize_source_event_phase6_overlay_load(source_event_phase6_context_,*source_event_phase5_profile_);
    initialize_source_event_phase6_executable_boot_80068000(source_event_phase6_context_);
    initialize_source_prop_foreign_globals_from_executable_load(source_prop_foreign_globals_,
        source_event_scene_overlay_generation_.value,true);
    return true;
}
void RuntimeSession::bind_source_event_phase2_package(SourceEventPhase2Package package) noexcept {
    source_event_phase2_package_=package;
    // Installing metadata alone never supplies live source initialization.
    source_event_phase2_bound_=false;
    source_event_command_bound_=false;
}
void RuntimeSession::bind_source_event_command_package(SourceEventCommandPackage package) noexcept {
    source_event_command_package_=package;source_event_command_bound_=false;
}
bool RuntimeSession::deliver_source_event_cd_receipts(const SourceEventCommandInputs& inputs) noexcept {
    if(!source_event_command_bound_||inputs.receipt_count==0||
       inputs.receipt_count>inputs.receipts.size()||
       source_event_cd_inputs_.receipt_count+inputs.receipt_count>source_event_cd_inputs_.receipts.size())return false;
    for(size_t i=0;i<inputs.receipt_count;++i)
        source_event_cd_inputs_.receipts[source_event_cd_inputs_.receipt_count+i]=inputs.receipts[i];
    source_event_cd_inputs_.receipt_count+=inputs.receipt_count;return true;
}

void RuntimeSession::tick(const RuntimeInputFrame& in,SourceRngService* candidate_rng){
    ++frame_counter_;
    tick_rng_=candidate_rng;
    if(source_main_loop_pads_bound_)(void)service_source_main_loop_digital_pad_adapter(in.held_psx_mask,in.pressed_psx_mask);
    tick_actor_detection_globals_8005c2b8(actor_detection_globals_);
    if(active_cutscene_id_){
        if(in.skip_held&&cutscene_skippable()){if(cutscene_skip_hold_frames_<60)++cutscene_skip_hold_frames_;if(cutscene_skip_hold_frames_>=60){apply_active_cutscene_completion();return;}}else cutscene_skip_hold_frames_=0;
    }
    const auto source_player_gate=source_event_consumers_bound_
        ?source_player_update_gate_8003c07c(player_,source_event_player_known_):std::optional<bool>{};
    const bool gameplay_owned=!(dialogue_.active&&dialogue_.gates_gameplay)&&
        (camera_.owner==RuntimeCameraOwner::Gameplay||in.source_event_player_position.has_value())&&
        !active_cutscene_id_
        &&(!source_player_gate||*source_player_gate);
    if(gameplay_owned){
        RuntimeInputFrame selected=in;
        if(in.source_event_player_position)selected.held_psx_mask=selected.pressed_psx_mask=0;
        // ST03 NPC talk: the original puts the player in action 0x10 (talk pose), which takes no
        // pad input; the pose itself is not ported, the pad is held off instead (CANDIDATE).
        if((stage_==3||stage_==4||stage_==5||stage_==6||stage_==9||stage_==0x0C)&&(st03_talk_active_||save_screen_frames_||workshop_.active||(st03_event8_.active&&(st03_event8_.event==0x60||st03_event8_.event==0x61))||(stage_==4&&(st04_area0_state_==11||st04_area0_state_==12))||((stage_==5||stage_==6)&&st03_event8_.active)))selected.held_psx_mask=selected.pressed_psx_mask=0;
        update_input_compat(selected);
        // 0x8003C07C: +0xBD 0x40 zeroes the pad, 0x20 takes event 0's 0x800C0F96.
        (void)source_player_input_select_8003c07c(player_,source_door_event0_.forced_pad);
        if(in.source_event_player_position){
            player_position_=*in.source_event_player_position;
            sync_primary_position_to_compat();
            player_contact_={};
        }
        // Player state 3 runs for the events that own it (door event 0, ST03
        // event 8) and for the release step (+9 = 3) after either ended.
        // S7: ST04 area 0 states 11/12 (the kids' scene) own it too (0x801007B4 sets +8 = 3).
        else if(player_.bytes[8]==3&&(source_door_event0_.active||st03_event8_.active||player_.bytes[9]==3||
                (stage_==4&&(st04_area0_state_==11||st04_area0_state_==12)))){
            source_player_state3_80041b8c(player_);sync_primary_position_from_fixed();}
        else if(player_.bytes[8]==0)source_player_state0_8003c7b0(player_);
        else if(player_.bytes[8]==2){
            // 0x80041AB0: mirrors, the contact query, then main phase 9 once.
            l3_pl00_snapshot_collision_pose(&player_);
            player_.bytes[0x75]=player_.bytes[0x74];player_.bytes[0xAD]=player_.bytes[0xAC];player_.bytes[0x77]=player_.bytes[0x76];
            wr16w(player_,0xB2,rd16w(player_,0x6E));
            update_player_contact();
            if(player_.bytes[9]==0){game_over_request_=true;++player_.bytes[9];}
        }
        else{update_player_motion();update_player_contact();}
        update_source_door_event();
        // CANDIDATE order: event 0 after the player, then the door objects.
        update_source_door_event0();update_source_door_objects();update_source_fade_type21();
        // 0x8003F5D8/0x8003F7F0 call 0x800411DC from the idle/walk states.
        update_action_check_800411dc();
        if(candidate_combat_enabled_){update_lock_on(in);if(in.fire_pressed)spawn_buster_projectile();}
        else locked_target_index_.reset();
    }
    else{update_input_compat({});locked_target_index_.reset();}
    update_conditional_spawns();
    // Area 1's static list puts E0/07 before E0/06 (pool order, CANDIDATE).
    update_e007_objects();
    update_e008_objects(candidate_rng);
    update_e005_objects(candidate_rng);
    update_tutorial_triggers();
    SourceEventInputs source_event_input;
    source_event_input.flags=&source_event_flags_;
    source_event_input.stage_800c1b60=source_event_stage_;
    source_event_input.transition_status_800c356c=source_event_transition_;
    source_event_input.player_hp_800b521e=source_event_hp_;
    source_event_input.busy_80098a72=source_event_busy_;
    if(source_event_consumers_bound_) {
        source_event_input.player_work=&player_;
        source_event_input.player_known=&source_event_player_known_;
        source_event_input.driver=&source_event_driver_;
        source_event_input.driver_intents=&source_event_driver_intents_;
        source_event_input.byte_800c1b93=source_event_byte_800c1b93_;
    }
    if(source_event_phase2_bound_&&source_event_phase2_package_) {
        source_event_input.phase2_context=&source_event_phase2_context_;
        source_event_input.phase2_profile=&source_event_phase2_package_->profile;
        source_event_input.command_queue=&source_event_commands_;
        source_event_input.phase2_intents=&source_event_phase2_intents_;
    }

    // The command service has independent source ownership. Calling its exact
    // state machine supplies no transport success. The native scheduling order
    // remains a diagnostic integration until original frame chronology is proved.
    if(source_event_command_bound_&&source_event_command_package_) {
        source_event_command_result_=consume_source_event_command_dispatch_8001c95c(
            source_event_commands_,source_event_command_context_,source_event_command_package_->profile,
            source_event_cd_inputs_,&source_event_cd_mix_intents_);
        if(source_event_command_result_.committed&&source_event_command_result_.transport_receipts_consumed) {
            const size_t consumed=source_event_command_result_.transport_receipts_consumed;
            for(size_t i=consumed;i<source_event_cd_inputs_.receipt_count;++i)
                source_event_cd_inputs_.receipts[i-consumed]=source_event_cd_inputs_.receipts[i];
            source_event_cd_inputs_.receipt_count-=consumed;
        }
        source_event_input.byte_80098ab8=source_event_command_context_.byte_80098ab8;
    }
    source_event_input.fade_context=&source_fade_context_;
    source_event_input.fade_profile=source_fade_profile_?&*source_fade_profile_:nullptr;
    source_event_input.fade_intents=&source_fade_intents_;
    source_event_input.phase5_context=&source_event_phase5_context_;
    source_event_input.phase5_profile=source_event_phase5_profile_?&*source_event_phase5_profile_:nullptr;
    source_event_input.phase5_resources=source_event_phase5_resources_.resident_in(area_.ebd)
        ?&source_event_phase5_resources_:nullptr;
    source_event_input.phase6_context=&source_event_phase6_context_;
    source_event_input.phase6_profile=source_event_phase6_profile_?&*source_event_phase6_profile_:nullptr;
    source_event_input.scene_overlay_serial=mint_scene_overlay_serial();
    SourceEventHandoffInputs handoff;
    if(source_event_consumers_bound_){
        handoff.player=&player_;handoff.player_known=&source_event_player_known_;
        handoff.flags=&source_event_flags_;handoff.commands=&source_event_commands_;
        handoff.source_generation=source_event_scene_overlay_generation_.value;
        handoff.display=source_handoff_display_?&*source_handoff_display_:nullptr;
        source_event_input.handoff=&handoff;
    }
    SourceLoopSnapshotBoundary recorded_boundary;
    if(source_loop_snapshot_&&!source_loop_snapshot_admitted_) {
        recorded_boundary.recorded_replay_selected=true;
        if(source_event_work_) {
            const auto& work=*source_event_work_;
            if(work.known[0])recorded_boundary.event_active=work.raw[0];
            if(work.known[1])recorded_boundary.event_id=work.raw[1];
            if(work.known[4])recorded_boundary.event_phase=work.raw[4];
        }
        // These named replay owners come from the explicitly selected capture;
        // they are not recovered native boot globals or a universal retail seed.
        recorded_boundary.main_phase=source_loop_snapshot_->main_phase;
        recorded_boundary.subphase=source_loop_snapshot_->subphase;
        recorded_boundary.cadence=source_loop_snapshot_->cadence;
        recorded_boundary.scratch0=source_loop_snapshot_->scratch0;
        if(source_event_phase5_profile_&&source_event_phase5_resources_.matches(*source_event_phase5_profile_)&&
           source_event_phase5_resources_.resident_in(area_.ebd)) {
            recorded_boundary.owner=recorded_boundary.current_owner=this;
            recorded_boundary.generation=recorded_boundary.current_generation=source_event_scene_overlay_generation_.value;
            recorded_boundary.exe_sha256=source_loop_snapshot_->exe_sha256;
            recorded_boundary.overlay_sha256=source_loop_snapshot_->overlay_sha256;
            recorded_boundary.bios_sha256=source_loop_snapshot_->bios_sha256;
            recorded_boundary.ebd_sha256=source_event_phase5_profile_->ebd_source_digest;
        }
    }
    SourceEventRandomTapePrepared rng_prepared;
    const bool paired_resources=source_scene_rng_tape_.admitted()&&source_event_phase5_profile_&&
        source_event_phase5_resources_.matches(*source_event_phase5_profile_)&&source_event_phase5_resources_.resident_in(area_.ebd)&&
        source_event_phase5_profile_->ebd_source_digest==source_scene_rng_tape_.profile().ebd_sha256;
    const bool paired_constructor_boundary=paired_resources&&!source_scene_rng_constructor_admitted_&&source_event_work_&&
        source_event_work_->known[0]&&source_event_work_->known[1]&&source_event_work_->known[4]&&
        source_event_work_->active00()==1&&source_event_work_->event01()==1&&source_event_work_->phase04()==5;
    if(paired_resources&&source_scene_rng_constructor_admitted_&&source_event_work_&&source_event_phase6_profile_&&
       !source_event_phase6_context_.awaiting_camera_8001ec0c&&!source_event_phase6_context_.awaiting_timeline_8001f070&&
       !source_event_phase6_context_.awaiting_caller_801011e8&&
       source_event_phase6_selected_callback_8010102c(*source_event_work_,*source_event_phase6_profile_)==kSourceEventRandomEffectCallback){
        SourceEventRandomTapeContext context;context.work=&*source_event_work_;context.scene=&source_event_phase5_context_;
        context.callback=kSourceEventRandomEffectCallback;context.scratch_half=source_event_phase6_context_.scratch_half_1f800002;
        context.resource_owner_admitted=true;context.resource_owner=context.current_resource_owner=this;
        context.resource_generation=context.current_resource_generation=source_event_scene_overlay_generation_.value;
        const auto& profile=source_scene_rng_tape_.profile();context.exe_sha256=profile.exe_sha256;context.overlay_sha256=profile.overlay_sha256;
        context.bios_sha256=profile.bios_sha256;context.ebd_sha256=source_event_phase5_profile_->ebd_source_digest;
        rng_prepared=prepare_source_event_random_tape(source_scene_rng_tape_,context);
        source_scene_rng_tape_status_=rng_prepared.status;
        if(rng_prepared.status==SourceEventRandomTapeStatus::Ready){source_event_input.random_callback_receipts=&rng_prepared.receipts;
            source_event_input.random_callback_owner=&rng_prepared.receipt_owner;}
    }
    SourceEventCandidateRng candidate;
    if(candidate_rng&&candidate_rng->admitted()&&!source_scene_rng_tape_.admitted()){
        candidate.service=candidate_rng;candidate.source_generation=source_event_scene_overlay_generation_.value;
        candidate.update={frame_counter_,frame_counter_,SourceRngUpdatePhase::SceneEventCallback};
        source_event_input.candidate_rng=&candidate;
    }
    const bool event_was_active=source_event_work_&&source_event_work_->known[0]&&source_event_work_->active00();
    source_event_result_=step_source_event_pipeline(source_event_work_,source_event_profile_.get(),source_event_input);
    // 0x8001D9F0: when the handler left event +0 = 0, the dispatcher sets 0x380 + event in the
    // same frame. Event 1's hand-off (0x80101274) is that handler; it also cleared 0x604 in the
    // source bank, which the story flags take over here.
    if(event_was_active&&source_event_work_&&source_event_work_->known[0]&&!source_event_work_->active00()&&
       source_event_work_->known[1]){
        const uint8_t ev=source_event_work_->event01();
        if(ev==1&&(source_event_flags_.known[1540>>3u]&(1u<<(1540&7u)))&&!(source_event_flags_.values[1540>>3u]&(1u<<(1540&7u))))
            set_story_flag(1540,false);
        set_story_flag(uint16_t(0x380u+ev),true);
    }
    update_source_post_win_event(in);
    // Main phase 5 (Roll's workshop) replaces phase 3's world update while it runs.
    if(workshop_requested_){workshop_requested_=false;workshop_=start_st03_workshop();}
    if(workshop_.active)update_st03_workshop();
    else{
    update_st03_event8(in);
    update_st03_objects(candidate_rng);
    }
    // Oracle (US disc, New Game): 0x1F800074 reads 0 from phase 4 through the
    // constructor tick, where the class-40 initializer 0x8010C930 already runs
    // (same tick, after the event); the camera program writes it next tick.
    if(source_event_result_.committed&&source_event_result_.phase5_consumer_status==SourceEventPhase5Status::Consumed&&
       !source_event_phase6_context_.byte_1f800074)
        source_event_phase6_context_.byte_1f800074=uint8_t(0);
    if(paired_constructor_boundary&&source_event_result_.committed&&source_event_result_.phase5_consumer_status==SourceEventPhase5Status::Consumed){
        source_event_phase6_context_.scratch_half_1f800002=source_scene_rng_tape_.profile().constructor.scratch_half;
        source_scene_rng_constructor_admitted_=true;
    }
    if(rng_prepared.status==SourceEventRandomTapeStatus::Ready){
        const bool completed=source_event_result_.random_callback_status==SourceEventRandomEffectStatus::Consumed;
        source_scene_rng_tape_status_=commit_source_event_random_tape(source_scene_rng_tape_,rng_prepared,completed,
            source_event_result_.random_callback_consumed_count);
    }
    if(source_loop_snapshot_&&!source_loop_snapshot_admitted_) {
        recorded_boundary.constructor_consumed=source_event_result_.committed&&
            source_event_result_.phase5_consumer_status==SourceEventPhase5Status::Consumed;
        if(recorded_boundary.constructor_consumed)recorded_boundary.source_pc=kSourceLoopSnapshotConstructorPc;
        source_loop_snapshot_status_=evaluate_source_loop_snapshot_admission(&*source_loop_snapshot_,recorded_boundary);
        if(source_loop_snapshot_status_==SourceLoopSnapshotStatus::Ready) {
            source_event_phase6_context_.scratch_half_1f800002=source_loop_snapshot_->scratch_half;
            source_loop_snapshot_admitted_=true;
        }
    }

    if(source_event_result_.committed && source_event_result_.fade_consumer_status) {
        const auto& fade=source_fade_context_.work_80098a68;
        if(fade.known[10]&&fade.known[11]) {
            const uint16_t bits=uint16_t(fade.raw[10])|(uint16_t(fade.raw[11])<<8);
            source_event_busy_=static_cast<int16_t>(bits<=32767?int32_t(bits):int32_t(bits)-65536);
        }
    }
    if(save_screen_frames_&&!save_screen_open_)--save_screen_frames_;   // main phase 6 (Data's Save)
    update_projectiles();update_dialogue(in);update_camera();
}

BottomScreenModel RuntimeSession::bottom_screen_model()const{
    BottomScreenModel m; m.context=dialogue_.active?BottomScreenContext::Dialogue:(camera_.owner==RuntimeCameraOwner::Script?BottomScreenContext::Cinematic:BottomScreenContext::Gameplay);m.area_name_id=static_cast<uint16_t>(area_index_);m.hp=hp_;m.hp_max=hp_max_;m.money=source_money_800c1b2c_;m.buster_enabled=l3_pl00_shot_is_enabled(&player_);m.lock_on_active=locked_target_index_.has_value();m.objective_available=objective_.has_value();if(objective_)m.objective=*objective_;m.dialogue_history_count=history_.size();m.save_available=!dialogue_.active&&camera_.owner==RuntimeCameraOwner::Gameplay;m.cutscene_skip_available=cutscene_skippable();m.cutscene_skip_hold=cutscene_skip_hold_frames_;return m;
}
BottomScreenLayout RuntimeSession::bottom_screen_layout()const{return build_bottom_screen_layout(bottom_screen_model(),settings_);}

void RuntimeSession::set_story_flag(uint16_t bit,bool value){
    if(bit>=kL3StoryFlagBytes*8u)throw std::out_of_range("story flag out of range");
    const uint8_t mask=uint8_t(1u<<(bit&7u));auto& v=story_flags_[bit>>3u];if(value)v=uint8_t(v|mask);else v=uint8_t(v&uint8_t(~mask));
    if(bit<2048){auto& known=source_event_flags_.known[bit>>3u];known=uint8_t(known|mask);
        auto& source=source_event_flags_.values[bit>>3u];if(value)source=uint8_t(source|mask);else source=uint8_t(source&uint8_t(~mask));}
    if(value){   // 0x8001DA8C's extra writes (a clear has none): e.g. 0x558 also sets 0x5D8
        const auto fx=source_story_flag_set_effects_8001da8c(bit);
        for(uint8_t i=0;i<fx.clear_count;++i)set_story_flag(fx.clear[i],false);
        for(uint8_t i=0;i<fx.set_count;++i)set_story_flag(fx.set[i],true);
    }
}
bool RuntimeSession::story_flag(uint16_t bit)const{return bit<kL3StoryFlagBytes*8u && (story_flags_[bit>>3u]&(1u<<(bit&7u)))!=0;}
std::vector<uint8_t> RuntimeSession::raw_message_bank(size_t bank) const{
    if(!message_banks_||bank>=message_banks_->size())return {};
    return mml_message_raw_bytes((*message_banks_)[bank]);
}
void RuntimeSession::raise_life_max(uint16_t add) noexcept{hp_max_=uint16_t(hp_max_+add);hp_=hp_max_;wr16w(player_,0x6E,hp_);}
RuntimeSaveState RuntimeSession::native_save_state() const{return make_save_state(0x80000000u|(uint32_t(stage_)<<8)|uint32_t(map_area_index_&0xFFu));}
RuntimeSaveState RuntimeSession::make_save_state(uint32_t checkpoint)const{
    RuntimeSaveState s;s.checkpoint_id=checkpoint;s.area_id=static_cast<uint16_t>(area_index_);s.player_yaw=player_yaw();s.player_x=player_position_.x;s.player_y=player_position_.y;s.player_z=player_position_.z;s.hp=hp_;s.hp_max=hp_max_;s.play_frames=frame_counter_;s.qol=settings_;s.story_flags=story_flags_;return s;
}
void RuntimeSession::apply_save_state(const RuntimeSaveState&s){
    // This transaction prepares the fallible stage/work copy before publishing
    // location/collision identity and clears the same outgoing scene state as
    // an ordinary accepted transition. Saved scalar assignments cannot allocate.
    if(!transition_to_location(s.area_id,{s.player_x,s.player_y,s.player_z},s.player_yaw))
        throw std::runtime_error("save references an unregistered runtime location");
    hp_max_=s.hp_max?s.hp_max:1;hp_=std::min(s.hp,hp_max_);frame_counter_=s.play_frames;
    settings_=s.qol;story_flags_=s.story_flags;l3_qol_settings_sanitize(&settings_);
    // Native saves do not retain the original raw selector; a successful load
    // therefore invalidates fresh-game admission. Failed loads preserve it.
    source_stats_selector_.reset();
    source_event_work_.reset();source_event_flags_={};source_event_hp_.reset();
    source_event_player_known_={};source_event_driver_={};source_event_driver_intents_={};source_event_consumers_bound_=false;source_event_byte_800c1b93_.reset();
    source_event_phase2_bound_=false;source_event_phase2_context_={};source_event_commands_={};source_event_phase2_intents_={};
    source_event_command_bound_=false;source_event_command_context_={};source_event_cd_inputs_={};
    source_event_command_result_={};source_event_cd_mix_intents_={};
    source_event_transition_.reset();source_event_busy_.reset();source_event_result_={};
    source_fade_profile_.reset();source_fade_context_={};source_fade_intents_={};
    source_fade_callback_={};source_fade_endpoint_hold_.reset();
    source_effect_dispatch_lease_.invalidate();source_effect_dispatch_profile_.reset();source_prop_lift_profile_.reset();invalidate_source_prop_foreign_globals(source_prop_foreign_globals_);source_event_phase5_profile_.reset();source_event_phase5_context_={};source_event_phase5_resources_={};source_event_phase6_context_={};source_handoff_display_.reset();source_scene_actor40_initializer_globals_={};source_event_phase6_profile_.reset();
    invalidate_source_event_random_tape(source_scene_rng_tape_);source_scene_rng_constructor_admitted_=false;source_scene_rng_tape_status_=SourceEventRandomTapeStatus::Disabled;
    source_loop_snapshot_.reset();source_loop_snapshot_admitted_=false;source_loop_snapshot_status_=SourceLoopSnapshotStatus::Disabled;
    // The reset above also cleared the C0 pool the transition had filled; a
    // restored save is an area load, so spawn the area's C0 records again.
    (void)respawn_area_c0_objects();
}
RuntimeCheckpoint RuntimeSession::make_checkpoint(uint32_t id)const{return {make_save_state(id)};}
void RuntimeSession::restore_checkpoint(const RuntimeCheckpoint&cp){apply_save_state(cp.save);}

} // namespace l3

namespace l3 {
bool RuntimeSession::acknowledge_source_event_cd_mix(size_t count) noexcept {
    if(!source_event_command_bound_||!source_event_cd_mix_intents_.initialized||
       count>source_event_cd_mix_intents_.count)return false;
    for(size_t i=count;i<source_event_cd_mix_intents_.count;++i)
        source_event_cd_mix_intents_.records[i-count]=source_event_cd_mix_intents_.records[i];
    source_event_cd_mix_intents_.count-=count;return true;
}
} // namespace l3
