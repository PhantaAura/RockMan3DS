#include "legends3ds/actor_material.h"
#include "legends3ds/area_package.h"
#include "legends3ds/scene_e0.h"
#include <set>
#include <stdexcept>

namespace l3 {
uint32_t actor_material_word(const PbdTri& face) {
    return (uint32_t(face.clut)<<16)|face.tpage;
}
uint32_t actor_material_word(const PbdQuad& face) {
    return (uint32_t(face.clut)<<16)|face.tpage;
}
std::vector<uint32_t> collect_actor_material_words(const ActorMeshResource& resource) {
    if(resource.bindings.size()!=resource.model.parts.size())
        throw std::runtime_error("actor material mesh/binding count mismatch");
    std::set<uint32_t> words;
    for(size_t i=0;i<resource.bindings.size();++i){
        const auto raw=resource.bindings[i].material_word;
        const uint32_t expected=(raw&0xffff0000u)|uint16_t(raw|0x20u);
        const auto& p=resource.model.parts[i];
        const auto collect=[&](const auto& faces){for(const auto& f:faces){
            const auto word=actor_material_word(f);
            if(word!=expected)throw std::runtime_error("actor material face/binding mismatch");
            words.insert(word);
            if(words.size()>kActorMaterialEntryLimit)
                throw std::runtime_error("actor material count policy exceeded");
        }};
        collect(p.triangles);collect(p.quads);
    }
    return {words.begin(),words.end()};
}
std::vector<uint32_t> collect_admitted_actor_material_words(const EbdDirectory& ebd,
    const std::vector<uint32_t>& also_resident, size_t optional_cap) {
    std::set<uint32_t> words;
    const size_t cap=optional_cap<kActorMaterialOptionalEntryLimit?optional_cap:kActorMaterialOptionalEntryLimit;
    const auto fits=[&](const std::set<uint32_t>& grown){
        auto all=grown;all.insert(also_resident.begin(),also_resident.end());
        return all.size()<=cap;
    };
    for(size_t i=0;i<ebd.entries.size();++i){
        const auto& row=ebd.entries[i];
        if(row.object_class!=0x20||(row.subtype!=3&&row.subtype!=0x35))continue;
        const auto mesh=decode_ebd_actor_mesh(ebd,i);
        const auto row_words=collect_actor_material_words(mesh);
        words.insert(row_words.begin(),row_words.end());
        if(words.size()>kActorMaterialEntryLimit)
            throw std::runtime_error("actor material area count policy exceeded");
    }
    // Other class-0x20 rows: the NPCs and townspeople of later stages (ST03 05,
    // 11, 25 at the crash site) draw through the same actor path and pages; a row
    // the decoder rejects, or one past the cap, stays untextured (grey).
    if(!ebd.source_payload.empty())for(size_t i=0;i<ebd.entries.size();++i){
        const auto& row=ebd.entries[i];
        if(row.object_class!=0x20||row.subtype==3||row.subtype==0x35)continue;
        try{
            const auto row_words=collect_actor_material_words(decode_ebd_actor_mesh(ebd,i));
            auto grown=words;grown.insert(row_words.begin(),row_words.end());
            if(fits(grown))words=std::move(grown);
        }catch(const std::runtime_error&){}
    }
    // Family-0x60 static objects (the ST03 police car 60/0E and its siblings): one-part
    // meshes through the same pages (decode_ebd_class60_mesh).
    if(!ebd.source_payload.empty())for(size_t i=0;i<ebd.entries.size();++i){
        if(ebd.entries[i].object_class!=0x60)continue;
        try{
            const auto mesh=decode_ebd_class60_mesh(ebd,i,ActorMeshTier::NEAR,512*1024);
            const auto row_words=collect_actor_material_words(mesh);
            auto grown=words;grown.insert(row_words.begin(),row_words.end());
            if(fits(grown))words=std::move(grown);   // over the cap: untextured
        }catch(const std::runtime_error&){}   // rows the one-part decoder rejects stay untextured
    }
    // The Area 3 boss (class 40/02, spawned by event 3 rather than placed)
    // draws through the same pages; its runtime mesh is the NEAR scene
    // decode of the first 40/02 row.
    const auto boss=find_ebd_entries(ebd,0x40,2);
    if(!boss.empty()&&!ebd.source_payload.empty()){
        const auto mesh=decode_ebd_scene_actor40_mesh(ebd,boss.front(),ActorMeshTier::NEAR,512*1024);
        const auto row_words=collect_actor_material_words(mesh);
        words.insert(row_words.begin(),row_words.end());
        if(words.size()>kActorMaterialEntryLimit)
            throw std::runtime_error("actor material area count policy exceeded");
    }
    // Other family-0x40 rows draw through the same pages: the S11 Tron mech
    // (40/00, ST05 area 1, 0x8011A9EC) and the stage bosses. Optional within
    // the cap, NEAR scene decode as for 40/02; rejected rows stay untextured.
    if(!ebd.source_payload.empty())for(size_t i=0;i<ebd.entries.size();++i){
        if(ebd.entries[i].object_class!=0x40||(!boss.empty()&&i==boss.front()))continue;
        try{
            const auto mesh=decode_ebd_scene_actor40_mesh(ebd,i,ActorMeshTier::NEAR,512*1024);
            const auto row_words=collect_actor_material_words(mesh);
            auto grown=words;grown.insert(row_words.begin(),row_words.end());
            if(fits(grown))words=std::move(grown);
        }catch(const std::runtime_error&){}
    }
    return {words.begin(),words.end()};
}
std::vector<uint32_t> collect_admitted_e0_object_material_words(const EbdDirectory& ebd) {
    std::set<uint32_t> words;
    for(const uint8_t subtype:{uint8_t(5),uint8_t(8)})
        for(const auto row:find_ebd_entries(ebd,0xE0,subtype))
            for(const auto tier:{SceneE0MeshTier::Near,SceneE0MeshTier::Middle,SceneE0MeshTier::Far})
                words.insert(decode_scene_e0_mesh(ebd,row,tier).material_word);
    if(words.size()>kActorMaterialEntryLimit)
        throw std::runtime_error("E0 object material count policy exceeded");
    return {words.begin(),words.end()};
}
std::vector<uint32_t> collect_admitted_effect_material_words(const EbdDirectory& ebd) {
    std::set<uint32_t> words{kSourceEffect83MaterialWord,kSourceBusterShot81MaterialWordLevel0};
    for(const auto row:find_ebd_entries(ebd,0x80,0x80))
        for(const auto tier:{SceneE0MeshTier::Near,SceneE0MeshTier::Middle,SceneE0MeshTier::Far})
            words.insert(decode_scene_e0_mesh(ebd,row,tier).material_word);
    if(words.size()>kActorMaterialEntryLimit)
        throw std::runtime_error("effect material count policy exceeded");
    return {words.begin(),words.end()};
}
MaterialCache load_actor_material_cache(const std::vector<uint8_t>& bytes,uint64_t limit) {
    const auto header=inspect_l3material_cache(bytes,true);
    if(header.material_count>kActorMaterialEntryLimit)
        throw std::runtime_error("actor material cache count policy exceeded");
    (void)preflight_area_material_cache(bytes,limit);
    return load_l3material_cache(bytes,false);
}
std::array<float,2> actor_render_uv(uint8_t u,uint8_t v) {
    return {{(float(u)+0.5f)/256.f,1.f-(float(v)+0.5f)/256.f}};
}
} // namespace l3
