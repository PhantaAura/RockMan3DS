#include "legends3ds/actor_material.h"
#include "legends3ds/st00_source.h"
#include <algorithm>
#include <set>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc,char** argv){
 try{
    if(argc<4){std::cerr<<"usage: l3cook_actor_material_cache AREA.l3ebd OUT.l3mc UPLOAD_ORDER_CONTAINER.BIN... [--page-budget N]\n";return 2;}
    // --page-budget N (last): GPU texture pages the area leaves for this cache
    // (32 per area minus terrain, player and background pages); optional rows
    // stop there so the runtime never drops the whole cache at upload.
    size_t page_budget=l3::kActorMaterialOptionalEntryLimit;
    if(argc>=6&&std::string(argv[argc-2])=="--page-budget"){page_budget=size_t(std::stoul(argv[argc-1]));argc-=2;}
    const auto ebd=l3::load_l3ebd_directory(l3::read_file(argv[1]),true);
    // E0/05 and E0/08 meshes share this per-area cache (same uploads, same
    // last-writer VRAM order).
    const auto e0=l3::collect_admitted_e0_object_material_words(ebd);
    // Subtype-0x80 burst meshes and the subtype-0x83 puff word draw from the
    // same VRAM state.
    const auto fx=l3::collect_admitted_effect_material_words(ebd);
    std::vector<uint32_t> shared(e0);shared.insert(shared.end(),fx.begin(),fx.end());
    // Optional actor rows only fill what the decoded budget leaves after them.
    auto words=l3::collect_admitted_actor_material_words(ebd,shared,page_budget);
    words.insert(words.end(),shared.begin(),shared.end());
    std::sort(words.begin(),words.end());words.erase(std::unique(words.begin(),words.end()),words.end());
    if(words.size()>l3::kActorMaterialEntryLimit)throw std::runtime_error("actor material count policy exceeded");
    std::vector<l3::IndexedResource> uploads;
    for(int i=3;i<argc;++i){
        auto input=l3::scan_mml_indexed_resources(l3::read_file(argv[i]));
        uploads.insert(uploads.end(),std::make_move_iterator(input.begin()),std::make_move_iterator(input.end()));
    }
    std::vector<l3::MaterialVramDiagnostics> coverage;
    const auto cache=l3::build_material_cache(words,uploads,&coverage);
    const auto bytes=l3::cook_l3material_cache(cache);
    // Validate the exact runtime admission policy before emitting owner data.
    (void)l3::load_actor_material_cache(bytes);
    std::ofstream output(argv[2],std::ios::binary);output.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    if(!output)throw std::runtime_error("cannot write actor material cache");
    size_t resolved=0;for(size_t i=0;i<cache.entries.size();++i){const auto& e=cache.entries[i];resolved+=e.resolved;
        std::cout<<"word=0x"<<std::hex<<e.material_word<<std::dec<<" resolved="<<e.resolved
          <<" image_written="<<coverage[i].image_words_written<<'/'<<coverage[i].image_words_total
          <<" clut_written="<<coverage[i].palette_words_written<<'/'<<coverage[i].palette_words_total<<'\n';}
    // Rows whose words did not all make the cache draw (partly) untextured:
    // report them with the reason (the page budget, or a mesh the decoders reject).
    {
        const std::set<uint32_t> have(words.begin(),words.end());
        for(size_t i=0;i<ebd.entries.size();++i){
            const auto& row=ebd.entries[i];
            if(row.object_class!=0x20&&row.object_class!=0x40&&row.object_class!=0x60)continue;
            std::vector<uint32_t> need;const char* reason="page_budget";
            try{
                if(row.object_class==0x20)need=l3::collect_actor_material_words(l3::decode_ebd_actor_mesh(ebd,i));
                else if(row.object_class==0x40)need=l3::collect_actor_material_words(l3::decode_ebd_scene_actor40_mesh(ebd,i,l3::ActorMeshTier::NEAR,512*1024));
                else need=l3::collect_actor_material_words(l3::decode_ebd_class60_mesh(ebd,i,l3::ActorMeshTier::NEAR,512*1024));
            }catch(const std::exception&){reason="decoder_rejected";}
            size_t missing=0;for(const auto w:need)missing+=!have.count(w);
            if(missing||std::string(reason)=="decoder_rejected")
                std::cout<<"dropped row="<<i<<" class=0x"<<std::hex<<unsigned(row.object_class)<<" subtype=0x"<<unsigned(row.subtype)<<std::dec
                  <<" words="<<need.size()<<" missing="<<missing<<" reason="<<reason<<" page_budget="<<page_budget<<'\n';
        }
    }
    std::cout<<"actor_materials="<<cache.entries.size()<<" resolved="<<resolved<<" bytes="<<bytes.size()
      <<" shade=UNKNOWN upload_order=INHERITED_SOURCE_BACKED_PARTIAL retail_vram_comparison=UNKNOWN\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<"l3cook_actor_material_cache: "<<e.what()<<'\n';return 1;}
}
