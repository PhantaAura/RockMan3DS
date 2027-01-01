// Build with c++ -std=c++17 -fsanitize=address,undefined tests/online.cpp -o /tmp/dash-test
#include "../src/online/manifest.h"
#include "../src/online/report_format.h"
#include <cassert>
#include <string>
int main(){
    ReleaseInfo r{};
    std::string hash(64,'f');
    std::string manifest = "RockManDash2 Preview 12 2603456 "+hash+" 4360584 "+hash+" Report fixes.\n";
    assert(parse_release(manifest.c_str(),&r) && r.revision==12 && r.bytes[1]==4360584);
    assert(!strcmp(r.tag,"dash2-preview-12") && !strcmp(r.notes,"Report fixes."));
    for(const auto& bad : {std::string("RockMan3DS v1.5.4 16 ")+manifest.substr(manifest.find("2603456")),
          manifest+"second line",manifest.substr(0,60),std::string(manifest).replace(manifest.find("4360584"),7,"99999999"),
          std::string(manifest).replace(manifest.find(hash),1,"x"),std::string(manifest).replace(manifest.find("12"),2,"0")})
        assert(!parse_release(bad.c_str(),&r) && r.revision==12);
    FILE* f=tmpfile();assert(f);
    for(int i=0;i<800;i++)fprintf(f,"FRAME %d [mode=2 st=12 ar=1]: 29.9fps mem=14000KB snd(blk=1 xa=5 und=3)\n",i);
    fputs("sdmc:/private-data\nERR: disc sdmc:/private-data\n",f);
    char out[512]; bool clean=true;
    assert(report_tail(f,out,sizeof out,&clean) && !clean);
    assert(!strstr(out,"sdmc") && !strstr(out,"private-data"));
    assert(strstr(out,"Frame 799 stage 12/1 mode 2 fps 29.9 KB 14000 underruns 3\n"));
    fseek(f,0,SEEK_END); fputs(CLEAN_END "\n",f);
    assert(report_tail(f,out,sizeof out,&clean) && clean);
    fclose(f);
    puts("PASS MML2-only manifests, package size limits, diagnostic filtering, interruption detection");
}
