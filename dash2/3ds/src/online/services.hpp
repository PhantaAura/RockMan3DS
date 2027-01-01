#pragma once
#include "manifest.h"
static int system_model=255;
static bool online_dirty=false;
static int update_detail,update_network;
static Thread update_thread;
static ReleaseInfo latest,incoming;

static int report_sending;
static int network_status;
static int checking,update_cancelled,update_done,update_result,download_job;
static int confirm_download,download_dsx;
enum { UPDATE_IDLE, UPDATE_READY, UPDATE_UNAVAILABLE, UPDATE_SAVED, UPDATE_FAILED,
       UPDATE_EXISTS, UPDATE_STORAGE, UPDATE_MISMATCH };

static int update_available(void){
    return latest.revision>DASH_REVISION && !checking && update_result!=UPDATE_SAVED && update_result!=UPDATE_UNAVAILABLE;
}
static int cancelled(void){return __atomic_load_n(&update_cancelled,__ATOMIC_ACQUIRE);}
extern "C" void dash_cancel(void){

    __atomic_store_n(&update_cancelled,1,__ATOMIC_RELEASE);
}
static int update_get(char url[3072],u8 *data,u32 capacity,u32 *received){
    network_status=release_get(url,data,capacity,received,download_job,cancelled);
    return network_status==NET_OK;
}

static int download_release(void){
    char url[3072],name[80],path[160],part[176];
    snprintf(name,sizeof name,"RockManDash2-preview-%u.%s",latest.revision,download_dsx?"3dsx":"cia");
    snprintf(url,sizeof(url),"https://github.com/PhantaAura/RockMan3DS/releases/download/%s/RockManDash2.%s",latest.tag,download_dsx?"3dsx":"cia");
    snprintf(path,sizeof(path),DASH_ROOT "updates/%s",name);
    snprintf(part,sizeof(part),"%s.part",path);
    if(!access(path,F_OK))return UPDATE_EXISTS;
    u32 size=latest.bytes[download_dsx],got=0;
    u8 *data=(u8*)malloc(size+1);
    if(!data)return UPDATE_STORAGE;
    int result=UPDATE_FAILED;
    if(update_get(url,data,size+1,&got)){
        result=UPDATE_MISMATCH;
        if(got==size && !cancelled()){
            if(digest_matches(data,got,latest.hash[download_dsx]) && !cancelled()){
                result=UPDATE_STORAGE;
                mkdir(DASH_ROOT "updates",0777);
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
    int result=download_job?UPDATE_FAILED:UPDATE_UNAVAILABLE;
    if(download_job)result=download_release();
    else{
        const char *sites[]={"https://phantaaura.github.io/RockMan3DS/dash2-update.txt",UPDATE_MIRROR};
        for(unsigned i=0;i<2 && !cancelled();i++){
            char url[3072];
            strcpy(url,sites[i]);
            u8 buf[512]={0};
            u32 got=0;
            if(update_get(url,buf,sizeof(buf)-1,&got) && strlen((char*)buf)==got &&
               parse_release((char*)buf,&incoming)){
                result=UPDATE_READY;
                break;
            }
        }
    }
    __atomic_store_n(&update_done,result,__ATOMIC_RELEASE);
}
static void start_update(int download){
    if(report_sending || checking || (download && (!confirm_download || !update_available())))return;
    confirm_download=0;
    download_job=download;
    if(!download)download_dsx=envIsHomebrew();
    network_status=NET_OK;
    update_done=0;
    __atomic_store_n(&update_cancelled,0,__ATOMIC_RELEASE);
    update_thread=threadCreate(update_worker,NULL,65536,0x36,-2,false);
    checking=update_thread!=NULL;
    if(!checking){
        update_network=NET_SERVICE;
        update_detail=0;
        update_result=download?UPDATE_FAILED:UPDATE_UNAVAILABLE;
    }
    online_dirty=true;
}

static void finish_update(bool shutdown){
    if(!checking)return;
    if(!shutdown && !__atomic_load_n(&update_done,__ATOMIC_ACQUIRE))return;
    if(R_SUCCEEDED(threadJoin(update_thread,shutdown?UINT64_MAX:0))){
        threadFree(update_thread);
        checking=0;
        update_result=__atomic_load_n(&update_done,__ATOMIC_ACQUIRE);
        update_network=network_status; update_detail=(update_result==UPDATE_STORAGE || update_result==UPDATE_EXISTS)?0:network_detail();
        if(update_result==UPDATE_READY)latest=incoming;
        if(!shutdown)elysium_logf("Update result=%d network=%d detail=%d revision=%u",
            update_result,update_network,update_detail,latest.revision);

        online_dirty=true;
    }
}

#include "ui_report.h"
extern "C" void dash_shutdown(){
    dash_cancel();
    finish_report(true);
    finish_update(true);
}
extern "C" void dash_model(unsigned model){system_model=model;}
