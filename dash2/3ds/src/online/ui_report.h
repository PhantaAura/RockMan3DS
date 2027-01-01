#pragma once
#include "report_format.h"
#include "report_http.h"

enum { REPORT_HOME, REPORT_EDIT, REPORT_REVIEW };
static int report_screen, report_type=5, report_session=-1, report_model=-1;
static int report_ready,report_page,report_last,report_unclean,report_done;
static char report_desc[REPORT_DESC],report_payload[REPORT_LIMIT+1],report_receipt[13];
static char report_message[72];
static Thread report_thread;
static const char *const report_models[]={"3DS","3DS XL","New 3DS","2DS","New 3DS XL","New 2DS XL"};
static const char *report_console(void){
    return report_model<0 ? (system_model<6 ? report_models[system_model] : "3DS family") : report_models[report_model];
}
static int report_available(int n){
    struct stat st;
    char path[96];
    snprintf(path,sizeof path,DASH_ROOT "%s",report_logs[n]);
    return !stat(path,&st) && st.st_size>0;
}
static void report_init(void){
    if(report_ready)return;
    report_ready=1;
    FILE *f=fopen(DASH_ROOT "boot_prev.log","rb");
    if(f){
        char buf[32];
        bool clean=false;
        if(fseek(f,-(long)sizeof(CLEAN_END),SEEK_END)==0 &&
           fgets(buf,sizeof buf,f))clean=!strcmp(buf,CLEAN_END "\n");
        report_unclean=!clean;
        fclose(f);
    }
}
static void report_info(const char *msg){
    snprintf(report_message,sizeof report_message,"%s",msg);
    online_dirty=true;
}
static int prepare_report(void){
    if(!report_desc[0]){report_info("Describe the issue first.");return 0;}
    int n=snprintf(report_payload,sizeof report_payload,
        "RockManDash2 " DASH_VERSION "\nModel %s\nIssue %s\nLog %d\nDescription %s\n",
        report_console(),report_types[report_type],report_session,report_desc);
    constexpr size_t previewTail=512; // Keep the opt-in excerpt short enough to review.
    if(n<0 || (size_t)n+previewTail>sizeof(report_payload))return 0;
    if(report_session>=0){
        char path[96];
        snprintf(path,sizeof path,DASH_ROOT "%s",report_logs[report_session]);
        // elysium_logf flushes each line.
        FILE *f=fopen(path,"rb");
        bool clean=false;
        bool ok=f && report_tail(f,report_payload+n,previewTail,&clean);
        if(f)fclose(f);
        if(!ok || !report_payload[n]){report_info("No diagnostics. Try another log.");return 0;}
    }
    report_last=0;report_page=0;
    report_screen=REPORT_REVIEW;
    report_info("");
    return 1;
}
static void report_worker(void *unused){
    (void)unused;
    int rc=report_post(report_payload,report_receipt,cancelled);
    __atomic_store_n(&report_done,rc+1,__ATOMIC_RELEASE);
}
static void finish_report(bool shutdown){
    if(!report_sending)return;
    if(!shutdown && !__atomic_load_n(&report_done,__ATOMIC_ACQUIRE))return;
    if(R_FAILED(threadJoin(report_thread,shutdown?UINT64_MAX:0)))return;
    threadFree(report_thread);
    report_sending=0;
    int rc=__atomic_load_n(&report_done,__ATOMIC_ACQUIRE)-1;
    report_screen=REPORT_EDIT;
    elysium_logf("Report result=%d detail=%d",rc,network_detail());
    if(rc==NET_OK){
        snprintf(report_message,sizeof report_message,"Sent. ID %s",report_receipt);
        memset(report_desc,0,sizeof report_desc);
        report_session=-1;
        report_screen=REPORT_HOME;
    }else report_info(network_detail()==404?"Reporting unavailable. Save locally.":rc==NET_LIMIT?"Too many reports. Wait a minute.":
        rc==NET_CANCEL?"Interrupted. Delivery unconfirmed.":
        rc==NET_TLS?"TLS error. Check system date.":
        rc==NET_DNS?"DNS failed. Check network.":
        "Delivery unconfirmed. Review to retry.");
    memset(report_payload,0,sizeof report_payload);
    online_dirty=true;
}
static void report_action(int id){
    if(report_sending)return;
    report_info("");
    switch(id){
    case 100:report_screen=REPORT_EDIT;break;
    case 101:report_model=report_model==5?-1:report_model+1;break;
    case 102:report_type=(report_type+1)%6;break;
    case 103:{
        static SwkbdState keyboard;
        static char text[REPORT_DESC];
        swkbdInit(&keyboard,SWKBD_TYPE_NORMAL,2,160);
        swkbdSetValidation(&keyboard,SWKBD_NOTEMPTY_NOTBLANK,0,0);
        swkbdSetHintText(&keyboard,"What happened? No personal information.");
        swkbdSetInitialText(&keyboard,report_desc);
        if(swkbdInputText(&keyboard,text,sizeof text)==SWKBD_BUTTON_CONFIRM){
            for(char *p=text;*p;p++)if((unsigned char)*p<32 || *p==127)*p=' ';
            strcpy(report_desc,text);
        }
        memset(text,0,sizeof text);
        break;
    }
    case 104:
        do {report_session=report_session==4?-1:report_session+1;}
        while(report_session>=0 && !report_available(report_session));
        break;
    case 105:prepare_report();break;
    case 106:if(report_page){report_last=0;report_page--;}break;
    case 107:if(!report_last)report_page++;break;
    case 108:
        if(report_screen!=REPORT_REVIEW || !report_payload[0] || !report_last)break;
        if(!REPORT_HOST[0]){report_info("Uploads not configured. Save locally.");break;}
        if(checking){report_info("Wait for Software Updates.");break;}
        report_done=0;
        __atomic_store_n(&update_cancelled,0,__ATOMIC_RELEASE);
        report_thread=threadCreate(report_worker,NULL,65536,0x36,-2,false);
        report_sending=report_thread!=NULL;
        if(!report_sending)report_info("No memory. Save locally.");
        break;
    case 109:{
        if(report_screen!=REPORT_REVIEW || !report_payload[0])break;
        char path[112];
        snprintf(path,sizeof path,DASH_ROOT "report-%llu.txt",(unsigned long long)osGetTime());
        FILE *f=fopen(path,"w");
        int ok=f && fputs(report_payload,f)>=0;
        if(f && fclose(f))ok=0;
        report_info(ok?"Saved in /3ds/RockManDash2/":"SD write failed.");
        break;
    }
    }
}
static int report_hit(int x,int y){
    if(report_sending)return -1;
    if(y<36)return x>=236?74:-1;
    if(report_screen==REPORT_HOME)
        return y>=195?(x<195?20:21):y>=135 && y<168?100:-1;
    if(report_screen==REPORT_EDIT){
        if(y<168)return 101+(y-36)/33;
        return y>=195?105:-1;
    }
    if(y>=195)return x<190?109:(REPORT_HOST[0] && report_last?108:-1);
    if(y>=135 && y<166)return x<190?106:107;
    return -1;
}
