#pragma once
#include "issues_qr.h"
#define UI_REVISION 11
extern uint32_t psx_snd_get_underruns(void);
static u8 model_id=255;
static const char *console_name(void){
    static const char *names[]={"3DS","3DS XL","New 3DS","2DS","New 3DS XL","New 2DS XL"};
    return model_id<6?names[model_id]:(g_3ds_is_n3ds?"New 3DS family":"3DS family");
}
static int export_result;
static bool export_report(void){
    char file[112];
    snprintf(file,sizeof(file),UI_ROOT "report-%llu.txt",(unsigned long long)osGetTime());
    FILE *f=fopen(file,"w");
    if(!f)return false;
    fprintf(f,"RockMan3DS %s\nConsole %s\nStage %u Area %u Scenario %u\nGame %u/%u Player %u/%u\n",
        UI_VERSION,console_name(),Game_work.stage_no,Game_work.area_no,Game_work.sce_no,
        Game_work.routine_0,Game_work.routine_1,Player_work[0].routine_0,Player_work[0].routine_1);
    fprintf(f,"FPS %d.%d  Adaptive %d  Wide %d  Free linear KB %lu\nDSP %d  XA underruns %lu\nRecent log\n",
        g_3ds_fps_x10/10,g_3ds_fps_x10%10,g_3ds_60fps,g_3ds_widescreen,(unsigned long)linearSpaceFree()/1024,
        psx_snd_is_ready(),(unsigned long)psx_snd_get_underruns());
    for(int i=0;i<LOG_RING_LINES;i++){
        const char *s=g_log_ring[(g_log_head+i)%LOG_RING_LINES];
        if(*s)fprintf(f,"%s\n",s);
    }
    int ok=!ferror(f);
    if(fclose(f))ok=0;
    if(!ok)remove(file);
    return ok;
}
/* The optional request is a single public metadata GET. Never send the log,
 * console identifiers, or player data. Only the worker touches its own buffer. */
static Thread update_thread;
static int remote_revision,checking;
static LightLock request_lock;
static httpcContext *pending_request;
static int update_cancelled;

/* Keep the context alive until cancellation returns. The worker never
 * holds request_lock while waiting for network data. */
void psx_ui_cancel_update(void){
    if(!checking)return;
    LightLock_Lock(&request_lock);
    update_cancelled=1;
    if(pending_request)httpcCancelConnection(pending_request);
    LightLock_Unlock(&request_lock);
}
static char change_note[288];
static void update_worker(void *unused){
    (void)unused;
    int revision=-1;
    httpcContext ctx;
    if(R_SUCCEEDED(httpcInit(0))){
        if(R_SUCCEEDED(httpcOpenContext(&ctx,HTTPC_METHOD_GET,
                "https://phantaaura.github.io/RockMan3DS/unistore/rockman3ds.unistore",1))){
            u32 status=0;
            char buf[4096]={0};
            LightLock_Lock(&request_lock);
            bool start=!update_cancelled;
            LightLock_Unlock(&request_lock);
            bool started=start && R_SUCCEEDED(httpcBeginRequest(&ctx));
            LightLock_Lock(&request_lock);
            bool receive=started && !update_cancelled;
            if(receive)pending_request=&ctx;
            LightLock_Unlock(&request_lock);
            if(started && !receive)httpcCancelConnection(&ctx);
            if(receive &&
               R_SUCCEEDED(httpcGetResponseStatusCodeTimeout(&ctx,&status,2500000000ULL)) && status==200 &&
               httpcReceiveDataTimeout(&ctx,(u8*)buf,sizeof(buf)-1,2500000000ULL)==0){
                char *entry=strstr(buf,"\"revision\"");
                char *notes=strstr(buf,"\"releasenotes\"");
                int value=0;
                if(entry && sscanf(entry,"\"revision\" : %6d",&value)==1 && value>0){
                    revision=value;
                    if(notes && (notes=strchr(notes,':')) && (notes=strchr(notes,'"'))){
                        ++notes;
                        size_t n=strcspn(notes,"\"\r\n");
                        if(n>=sizeof(change_note))n=sizeof(change_note)-1;
                        memcpy(change_note,notes,n);change_note[n]=0;
                    }
                }
            }
            LightLock_Lock(&request_lock);
            pending_request=NULL;
            LightLock_Unlock(&request_lock);
            httpcCloseContext(&ctx);
        }
        httpcExit();
    }
    __atomic_store_n(&remote_revision,revision,__ATOMIC_RELEASE);
}
static void check_updates(void){
    if(checking||!notify_updates)return;
    LightLock_Init(&request_lock);update_cancelled=0;
    remote_revision=0;change_note[0]=0;
    update_thread=threadCreate(update_worker,NULL,24576,0x36,-2,false);
    checking=update_thread!=NULL;
    if(!checking)remote_revision=-1;
}
static void finish_update(bool shutdown){
    if(!checking)return;
    if(!shutdown && !__atomic_load_n(&remote_revision,__ATOMIC_ACQUIRE))return;
    if(R_SUCCEEDED(threadJoin(update_thread,shutdown?UINT64_MAX:0))){
        threadFree(update_thread);
        checking=0;
        psx_botui_invalidate();
    }
}
