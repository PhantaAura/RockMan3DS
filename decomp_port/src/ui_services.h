#pragma once
#include "issues_qr.h"
#define UI_REVISION 14
extern uint32_t psx_snd_get_underruns(void);
static u8 model_id=255;
static const char *console_name(void){
    static const char *names[]={"3DS","3DS XL","New 3DS","2DS","New 3DS XL","New 2DS XL"};
    return model_id<6?names[model_id]:(g_3ds_is_n3ds?"New 3DS family":"3DS family");
}
static int export_result;
extern bool psx_flush_log(void);
static bool copy_boot_log(FILE *out){
    if(!psx_flush_log())return false;
    FILE *in=fopen(UI_ROOT "boot.log","rb");
    if(!in)return false;
    char buf[1024];
    size_t n;
    while((n=fread(buf,1,sizeof buf,in))!=0){
        if(fwrite(buf,1,n,out)!=n)break;
    }
    bool ok=!n && feof(in) && !ferror(in);
    fclose(in);
    return ok;
}
static bool export_report(bool full){
    char file[112];
    snprintf(file,sizeof(file),UI_ROOT "report-%llu.txt",(unsigned long long)osGetTime());
    FILE *f=fopen(file,"w");
    if(!f)return false;
    fprintf(f,"RockMan3DS %s\nConsole %s\nStage %u Area %u Scenario %u\nGame %u/%u Player %u/%u\n",
        UI_VERSION,console_name(),Game_work.stage_no,Game_work.area_no,Game_work.sce_no,
        Game_work.routine_0,Game_work.routine_1,Player_work[0].routine_0,Player_work[0].routine_1);
    fprintf(f,"FPS %d.%d  Adaptive %d  Wide %d  Free linear KB %lu\nDSP %d  XA underruns %lu\n%s log\n",
        g_3ds_fps_x10/10,g_3ds_fps_x10%10,g_3ds_60fps,g_3ds_widescreen,(unsigned long)linearSpaceFree()/1024,
        psx_snd_is_ready(),(unsigned long)psx_snd_get_underruns(),full?"Full session":"Recent");
    bool copied=!full || copy_boot_log(f);
    if(!full)for(int i=0;i<LOG_RING_LINES;i++){
        const char *s=g_log_ring[(g_log_head+i)%LOG_RING_LINES];
        if(*s)fprintf(f,"%s\n",s);
    }
    int ok=copied && !ferror(f);
    if(fclose(f))ok=0;
    if(!ok)remove(file);
    return ok;
}
#include "ui_update.h"
#include "sha256.h"
static Thread update_thread;
static ReleaseInfo latest,incoming;
static LightLock request_lock;
static httpcContext *pending_request;
static int checking,update_cancelled,update_done,update_result,download_job;
static int confirm_download,download_dsx;
enum { UPDATE_IDLE, UPDATE_READY, UPDATE_OFFLINE, UPDATE_SAVED, UPDATE_FAILED,
       UPDATE_EXISTS, UPDATE_STORAGE, UPDATE_MISMATCH };

static int update_available(void){
    return latest.revision>UI_REVISION && !checking && update_result!=UPDATE_SAVED;
}
static int cancelled(void){return __atomic_load_n(&update_cancelled,__ATOMIC_ACQUIRE);}
void psx_ui_cancel_update(void){
    if(!checking)return;
    LightLock_Lock(&request_lock);
    __atomic_store_n(&update_cancelled,1,__ATOMIC_RELEASE);
    if(pending_request)httpcCancelConnection(pending_request);
    LightLock_Unlock(&request_lock);
}

/* Only the release host may redirect, and only to GitHub's asset CDN.
 * The request lock protects context lifetime, never the data transfer. */
static int update_get(char url[3072],u8 *data,u32 capacity,u32 *received){
    for(int hop=0;hop<=1 && !cancelled();hop++){
        httpcContext ctx;
        if(R_FAILED(httpcOpenContext(&ctx,HTTPC_METHOD_GET,url,1)))break;
        u32 status=0,total=0;
        int ok=0,redirect=0;
        httpcAddRequestHeaderField(&ctx,"User-Agent","RockMan3DS");
        if(!cancelled() && R_SUCCEEDED(httpcBeginRequest(&ctx))){
            LightLock_Lock(&request_lock);
            if(!cancelled())pending_request=&ctx;
            LightLock_Unlock(&request_lock);
            if(!cancelled() && R_SUCCEEDED(httpcGetResponseStatusCodeTimeout(&ctx,&status,4000000000ULL))){
                if(status==200){
                    while(total<capacity && !cancelled()){
                        u32 size=capacity-total;
                        if(size>32768)size=32768;
                        Result rc=httpcReceiveDataTimeout(&ctx,data+total,size,4000000000ULL);
                        if(rc!=0 && rc!=(Result)HTTPC_RESULTCODE_DOWNLOADPENDING)break;
                        u32 next=0,content=0;
                        if(R_FAILED(httpcGetDownloadSizeState(&ctx,&next,&content)) || next<=total || next>total+size)break;
                        total=next;
                        if(rc==0){ok=1;break;}
                    }
                }else if(download_job && !hop && (status==302 || status==301 || status==307)){
                    memset(url,0,3072);
                    redirect=R_SUCCEEDED(httpcGetResponseHeader(&ctx,"Location",url,3071)) &&
                             strstr(url,"https://release-assets.githubusercontent.com/")==url;
                }
            }
        }
        LightLock_Lock(&request_lock);
        pending_request=NULL;
        LightLock_Unlock(&request_lock);
        httpcCloseContext(&ctx);
        if(ok && !cancelled()){*received=total;return 1;}
        if(!redirect)break;
    }
    return 0;
}

static int download_release(void){
    char url[3072],name[80],path[160],part[176];
    package_name(name,sizeof(name),&latest,download_dsx);
    snprintf(url,sizeof(url),"https://github.com/PhantaAura/RockMan3DS/releases/download/%s/%s",latest.tag,name);
    snprintf(path,sizeof(path),UI_ROOT "updates/%s",name);
    snprintf(part,sizeof(part),"%s.part",path);
    if(!access(path,F_OK))return UPDATE_EXISTS;
    u32 size=latest.bytes[download_dsx],got=0;
    u8 *data=malloc(size+1);
    if(!data)return UPDATE_STORAGE;
    int result=UPDATE_FAILED;
    if(update_get(url,data,size+1,&got)){
        u8 hash[32];
        char hex[65];
        result=UPDATE_MISMATCH;
        if(got==size){
            SHA256_CTX digest;
            sha256_init(&digest);
            sha256_update(&digest,data,got);
            sha256_final(&digest,hash);
            for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",hash[i]);
            if(!cancelled() && !strcmp(hex,latest.hash[download_dsx])){
                result=UPDATE_STORAGE;
                mkdir(UI_ROOT "updates",0777);
                FILE *f=fopen(part,"wb");
                if(f){
                    int written=fwrite(data,1,size,f)==size;
                    if(fclose(f))written=0;
                    if(written && !cancelled() && access(path,F_OK) && !rename(part,path))result=UPDATE_SAVED;
                    else remove(part);
                }
            }
        }
    }
    free(data);
    return result;
}

static void update_worker(void *unused){
    (void)unused;
    int result=download_job?UPDATE_FAILED:UPDATE_OFFLINE;
    if(R_SUCCEEDED(httpcInit(0))){
        if(download_job)result=download_release();
        else{
            char url[3072]="https://phantaaura.github.io/RockMan3DS/update.txt";
            u8 buf[512]={0};
            u32 got=0;
            if(update_get(url,buf,sizeof(buf)-1,&got) && strlen((char*)buf)==got &&
               parse_release((char*)buf,&incoming))result=UPDATE_READY;
        }
        httpcExit();
    }
    __atomic_store_n(&update_done,result,__ATOMIC_RELEASE);
}
static void start_update(int download){
    if(checking || (download && (!confirm_download || !update_available())))return;
    confirm_download=0;
    download_job=download;
    download_dsx=envIsHomebrew();
    LightLock_Init(&request_lock);
    update_cancelled=update_done=0;
    update_thread=threadCreate(update_worker,NULL,32768,0x36,-2,false);
    checking=update_thread!=NULL;
    if(!checking)update_result=download?UPDATE_FAILED:UPDATE_OFFLINE;
    psx_botui_invalidate();
}
static void check_updates(void){if(notify_updates)start_update(0);}
static void finish_update(bool shutdown){
    if(!checking)return;
    if(!shutdown && !__atomic_load_n(&update_done,__ATOMIC_ACQUIRE))return;
    if(R_SUCCEEDED(threadJoin(update_thread,shutdown?UINT64_MAX:0))){
        threadFree(update_thread);
        checking=0;
        update_result=__atomic_load_n(&update_done,__ATOMIC_ACQUIRE);
        if(update_result==UPDATE_READY)latest=incoming;
        if(update_result==UPDATE_OFFLINE)memset(&latest,0,sizeof(latest));
        psx_botui_invalidate();
    }
}
