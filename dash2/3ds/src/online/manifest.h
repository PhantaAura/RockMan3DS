#pragma once
#include <stdio.h>
#include <string.h>
struct ReleaseInfo {
    char tag[32],notes[161],hash[2][65];
    unsigned revision,bytes[2];
};
static bool parse_release(const char *text, ReleaseInfo *out) {
    ReleaseInfo r{};
    int n=0;
    if(sscanf(text,"RockManDash2 Preview %6u %8u %64[0123456789abcdef] %8u %64[0123456789abcdef] %160[ -~]%n",
              &r.revision,&r.bytes[0],r.hash[0],&r.bytes[1],r.hash[1],r.notes,&n)!=6 ||
       !n || text[n+strspn(text+n,"\r\n")] || !r.revision || r.revision>999999)return false;
    for(int i=0;i<2;i++)if(r.bytes[i]<1024 || r.bytes[i]>8*1024*1024 || strlen(r.hash[i])!=64)return false;
    snprintf(r.tag,sizeof(r.tag),"dash2-preview-%u",r.revision);
    *out=r;
    return true;
}
