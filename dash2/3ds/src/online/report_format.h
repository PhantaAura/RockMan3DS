#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#define REPORT_LIMIT 6144
#define REPORT_DESC 641
#define CLEAN_END "SESSION EXIT OK"
static const char *const report_logs[]={"boot.log","boot_prev.log","boot_prev2.log","boot_prev3.log","boot_prev4.log"};
static const char *const report_types[]={"Crash","Softlock","Graphics","Sound","Controls","Other"};

/* No raw log lines, memory addresses, filenames or save contents leave the SD card. */
static bool report_tail(FILE *f,char *out,size_t capacity,bool *clean){
    if(fseek(f,0,SEEK_END))return false;
    long len=ftell(f);
    if(len<=0 || fseek(f,len>16384?len-16384:0,SEEK_SET))return false;
    if(len>16384){int c;do c=fgetc(f);while(c!=EOF && c!='\n');}
    char line[320],entry[128];
    size_t used=0;
    out[0]=0; *clean=false;
    while(fgets(line,sizeof line,f)){
        line[strcspn(line,"\r\n")]=0;
        *clean=!strcmp(line,CLEAN_END);
        unsigned frame,st,ar,sc,fps,part,mem,ur;
        int result,network,detail;
        char *pos;
        if(sscanf(line,"FRAME %u [mode=%u st=%u ar=%u]: %u.%ufps",&frame,&sc,&st,&ar,&fps,&part)==6){
            mem=ur=0;
            if((pos=strstr(line," mem=")))sscanf(pos," mem=%u",&mem);
            if((pos=strstr(line," und=")))sscanf(pos," und=%u",&ur);
            snprintf(entry,sizeof entry,"Frame %u stage %u/%u mode %u fps %u.%u KB %u underruns %u\n",frame,st,ar,sc,fps,part,mem,ur);
        }else if(sscanf(line,"Update result=%d network=%d detail=%d revision=%u",&result,&network,&detail,&st)==4){
            snprintf(entry,sizeof entry,"Update %d network %d detail %d revision %u\n",result,network,detail,st);
        }else if(!strncmp(line,"ERR",3)||!strncmp(line,"WARN",4)){
            const char *what=strstr(line,"texture")?"texture":strstr(line,"VBO")?"vertices":
              strstr(line,"OT ")?"graphics":strstr(line,"CD ")?"disc":strstr(line,"sound")?"sound":
              strstr(line,"memory")?"memory":"other";
            snprintf(entry,sizeof entry,"%s %s\n",line[0]=='E'?"Error":"Warning",what);
        }else if(sscanf(line,"=== RockManDash2 Preview %6u",&st)==1){
            snprintf(entry,sizeof entry,"Session Preview %u\n",st);
        }else if(!used && !strncmp(line,"=== Elysium-3DS ",16)){
            strcpy(entry,"Session Preview 1\n");
        }else continue;
        size_t n=strlen(entry);
        if(n>=capacity)continue;
        while(used+n>=capacity){
            const char *next=strchr(out,'\n')+1;
            used-=next-out;
            memmove(out,next,used+1);
        }
        memcpy(out+used,entry,n+1);used+=n;
    }
    return !ferror(f);
}
