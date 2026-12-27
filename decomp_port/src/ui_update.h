#pragma once
/* Compact public release manifest. Filenames are derived locally. */
typedef struct {
    char tag[24],notes[161],hash[2][65];
    unsigned revision,bytes[2];
} ReleaseInfo;

static int parse_release(const char *text,ReleaseInfo *out){
    ReleaseInfo r={0};
    unsigned major,minor,patch;
    int n=0;
    if(sscanf(text,"RockMan3DS v%4u.%4u.%4u %6u %8u %64[0123456789abcdef] %8u %64[0123456789abcdef] %160[^\r\n]%n",
              &major,&minor,&patch,&r.revision,&r.bytes[0],r.hash[0],&r.bytes[1],r.hash[1],r.notes,&n)!=9 ||
       !n || text[n+strspn(text+n,"\r\n")] || !r.revision || r.revision>999999 ||
       major>9999 || minor>9999 || patch>9999)return 0;
    for(int i=0;i<2;i++)if(r.bytes[i]<1024 || r.bytes[i]>4*1024*1024 || strlen(r.hash[i])!=64)return 0;
    snprintf(r.tag,sizeof(r.tag),"v%u.%u.%u",major,minor,patch);
    *out=r;
    return 1;
}

static void package_name(char *out,size_t size,const ReleaseInfo *r,int dsx){
    snprintf(out,size,"RockMan3DS-%s-r%u.%s",r->tag,r->revision,dsx?"3dsx":"cia");
}
