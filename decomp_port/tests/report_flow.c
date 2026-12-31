/* Build on a host in a temporary directory. No console files are read. */
#include <assert.h>
#include <stdint.h>
#include <sys/stat.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include "update_http.h"
#define UI_ROOT "./"
#define UI_VERSION "v1.5.4 r16"
#define REPORT_HOST "unit.example.workers.dev"
#define R_FAILED(r) ((r)<0)
typedef void *Thread;
typedef int SwkbdState;
enum { SWKBD_BUTTON_CONFIRM=1, SWKBD_TYPE_NORMAL, SWKBD_NOTEMPTY_NOTBLANK };
#define swkbdInit(...) ((void)0)
#define swkbdSetHintText(...) ((void)0)
#define swkbdSetValidation(...) ((void)0)
#define swkbdSetInitialText(...) ((void)0)
#define swkbdInputText(k,t,n) (strcpy(t,"After the door opens"),1)
#define threadCreate(f,a,b,c,d,e) (f(a),(void*)1)
#define threadJoin(t,w) 0
#define threadFree(t) ((void)0)
#define osGetTime() 12345
static int export_result,report_sending,checking,update_cancelled,count,result;
static int cancelled(void){return 0;}
static int psx_flush_log(void){return 1;}
static void psx_botui_invalidate(void){}
static const char *console_name(void){return "3DS XL";}
int report_post(const char *body,char receipt[13],int (*stop)(void)){
    assert(!stop());count++;
    assert(strstr(body,"Log 1\n") && strstr(body,"Frame 420") && !strstr(body,"secret"));
    strcpy(receipt,"123456abcdef");return result;
}
#include "ui_report.h"
int main(void){
    FILE *f=fopen("boot_prev.log","w");assert(f);
    fputs("=== RockMan3DS v1.5.4 r16 ===\nERR: missing CD file sdmc:/secret\n"
          "FRAME 420 [st=3 ar=2 sc=1]: 29.9fps mem=12000KB snd(xa=0 ur=2)\n",f);
    fclose(f);
    report_init();assert(report_unclean && report_session==-1);
    report_action(100);report_action(105);assert(report_screen==REPORT_EDIT);
    report_action(101);assert(!strcmp(report_console(),"3DS"));
    report_action(102);report_action(103);report_action(105);
    assert(strstr(report_payload,"Log -1\n") && !strstr(report_payload,"Frame"));
    report_screen=REPORT_EDIT;
    report_action(104);assert(report_session==1);
    report_action(105);assert(report_screen==REPORT_REVIEW);
    report_action(108);assert(!count); /* review required */
    report_last=1;report_action(109);assert(!count);
    checking=1;report_action(108);assert(!count);
    checking=0;result=NET_CONNECT;report_action(108);report_action(108);
    assert(count==1);finish_report(false);assert(report_desc[0] && !report_sending);
    report_action(105);report_last=1;result=NET_OK;report_action(108);
    finish_report(false);assert(count==2 && !report_desc[0] && report_session==-1);
    assert(strstr(report_message,"123456abcdef"));
    puts("PASS report UI, prior session, opt-in, local save, failure and success");
}
