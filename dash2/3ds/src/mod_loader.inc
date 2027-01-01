// Included by disc_3ds.cpp. Disc and mod reads share g_disc_mutex.
// A D2M1 record contains one little-endian header and a 2048-byte XOR delta.
namespace dashmods {
constexpr char dir[] = "sdmc:/3ds/RockManDash2/mods/";
constexpr uint32_t length = 2048;
struct Entry { uint32_t sector, before, after; };
static_assert(sizeof(Entry)==12);
static FILE *pack;
static std::vector<Entry> entries;
static std::vector<std::string> names{"Off"};
static size_t running, choice;
static const char *message = "Changes take effect after restart.";
static uint32_t offsets[] = {0x80,0xb60,0x26f0,0x2b40,0x1dd0,0x2220,0x1800};
const char *active(){return names[running].c_str();}
const char *selected(){return names[choice].c_str();}
const char *status(){return message;}
uint32_t mesh_offset(int block){return offsets[block];}

static uint32_t checksum(const uint8_t *p) {
    uint32_t h=2166136261u;
    for(unsigned i=0;i<length;i++)h=(h^p[i])*16777619u;
    return h;
}
static bool apply(FILE *f,const Entry &e,uint8_t *data) {
    uint8_t delta[length];
    if(checksum(data)!=e.before || fread(delta,1,length,f)!=length)return false;
    for(unsigned i=0;i<length;i++)data[i]^=delta[i];
    return checksum(data)==e.after;
}
static bool read(uint32_t lba,uint8_t *data) {
    if(!g_disc_image.read_user_data(lba,data))return false;
    if(!pack)return true;
    auto it=std::lower_bound(entries.begin(),entries.end(),lba,
        [](const Entry& e,uint32_t n){return e.sector<n;});
    if(it==entries.end() || it->sector!=lba)return true;
    long pos=12+(it-entries.begin())*(sizeof(Entry)+length)+sizeof(Entry);
    if(fseek(pack,pos,SEEK_SET) || !apply(pack,*it,data)){
        elysium_logf("ERR: mod read failed at sector %lu",(unsigned long)lba);
        return false;
    }
    return true;
}

static bool validate(FILE *f,const std::vector<DataFolder::File>& files) {
    uint32_t h[3];
    if(fread(h,1,12,f)!=12 || memcmp(h,"D2M1",4) || h[1]!=g_disc_image.sector_count() ||
       !h[2] || h[2]>4096)return false;
    uint32_t pending[7];
    memcpy(pending,offsets,sizeof pending);
    entries.clear();
    entries.reserve(h[2]);
    for(unsigned i=0;i<h[2];i++){
        Entry e;
        uint8_t data[length];
        if(fread(&e,1,sizeof e,f)!=sizeof e || e.sector>=h[1] ||
           (i && e.sector<=entries.back().sector))return false;
        auto file=std::find_if(files.begin(),files.end(),[&](const DataFolder::File& a){
            return a.kind==DataFolder::Kind::Ordinary && e.sector>=a.disc_sector &&
                   e.sector-a.disc_sector<a.sectors;
        });
        if(file==files.end() || !g_disc_image.read_user_data(e.sector,data))return false;
        if(file->path=="SLUS_011.40"){
            // The US executable's player table is compiled into the native port.
            // Only translate the supported seven data pointers, never PS1 code.
            constexpr unsigned table=(486284%2352)-24;
            if(e.sector!=486284/2352)return false;
            uint8_t original[length]; memcpy(original,data,length);
            if(!apply(f,e,data) || memcmp(original,data,table) ||
               memcmp(original+table+28,data+table+28,length-table-28))return false;
            constexpr uint32_t alt[]={0x90,0x130,0x230,0x2b40,0x1d0,0x290,0x190};
            for(int j=0;j<7;j++){
                uint32_t addr; memcpy(&addr,data+table+4*j,4);
                if((addr&0x7fffffffU)!=0x110800+alt[j])return false;
                pending[j]=alt[j];
            }
        }else if((file->path.rfind("COMMON/",0)!=0 && file->path.rfind("DAT/",0)!=0)
                 || !apply(f,e,data))return false;
        entries.push_back(e);
    }
    if(fgetc(f)!=EOF || ferror(f))return false;
    memcpy(offsets,pending,sizeof pending);
    for(int i=0;i<7;i++)g_playerMeshes[i]=g_fileMemory+(0x80110800u-FILE_MEMORY_START)+offsets[i];
    return true;
}
static void mount(Region region,const std::vector<DataFolder::File>& files){
    mkdir(dir,0777);
    if(DIR *d=opendir(dir)){
        while(auto *e=readdir(d)){
            std::string s=e->d_name;
            if(s.size()>4 && s.size()<=44 && ends_with_ci(s,".d2m") && s.front()!='.' &&
               names.size()<65)names.push_back(s.substr(0,s.size()-4));
        }
        closedir(d);
    }
    std::sort(names.begin()+1,names.end());
    FILE *cfg=fopen((std::string(dir)+"active.txt").c_str(),"rb");
    if(!cfg){if(names.size()==1)message="Add .d2m files to the mods folder.";return;}
    char line[64]={};
    if(fgets(line,sizeof line,cfg))line[strcspn(line,"\r\n")]=0;
    fclose(cfg);
    auto it=std::find(names.begin(),names.end(),line);
    if(it==names.end()){message="Selected mod missing. Using original.";return;}
    choice=it-names.begin();
    if(!choice)return;
    hidScanInput();
    if(hidKeysHeld()&KEY_L){message="Bypassed with L for this session.";return;}
    FILE *f=fopen((std::string(dir)+*it+".d2m").c_str(),"rb");
    if(!f || region!=Region::Us || !validate(f,files)){
        if(f)fclose(f);
        entries.clear();
        message="Mod or disc mismatch. Using original.";
        elysium_logf("WARN: mod validation failed, using original disc");
        return;
    }
    running=choice;
    pack=f;
    elysium_logf("MOD active: %s sectors=%u body=%lx",active(),(unsigned)entries.size(),(unsigned long)offsets[0]);
}
void cycle(){
    if(names.size()==1){message="Add .d2m files to the mods folder.";return;}
    size_t next=(choice+1)%names.size();
    auto path=std::string(dir)+"active.txt";
    FILE *f=fopen(path.c_str(),"wb");
    bool ok=f && fprintf(f,"%s\n",names[next].c_str())>0;
    if(f && fclose(f))ok=false;
    if(ok)choice=next;
    message=!ok?"Could not save mod selection.":choice==running?"Selection saved.":"Restart the game to apply.";
}
}
