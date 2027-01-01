#pragma once
#include "code_8005C258.h"
#include "code_80037534.h"
#include "sub_scrn.h"
#include <math.h>
extern sint32 D_8009878C,D_80098794;
extern uint8 *D_8009882C;
#define INDIGO 0x17244f
#define NAVY 0x111d3a
#define STEEL 0x365879
#define SILVER 0xa7b7cb
#define WHITE 0xf0f2f5
#define COBALT 0x325ebd
#define GOLD 0xe6b94c
#define MINT 0x70af99
static void box(int x,int y,int w,int h,unsigned c){
    draw_rect(x,y,w,h,c>>16,c>>8,c,255);
}
static void label(int x,int y,int w,float size,const char *s,unsigned c,int centered){
    s=ui_tr(s);
    size*=1.15f;
    float width=measure_text(size,s);
    if(width>w && width>0){size*=w/width;width=w;}
    float tx=x+(centered?(w-width)*.5f:0);
    draw_text_raw(tx,y-1,size,s,c>>16,c>>8,c,255);
    if(size>.50f)draw_text_raw(tx+(size>.60f?.82f:.48f),y-1,size,s,c>>16,c>>8,c,size>.60f?203:140);
}
static void window_frame(int x,int y,int w,int h,unsigned fill,int opacity,int selected){
    unsigned edge=selected?WHITE:SILVER;
    draw_rect(x+1,y+1,w-2,h-2,fill>>16,fill>>8,fill,opacity);
    box(x+2,y,w-4,1,edge);
    box(x+2,y+h-1,w-4,1,edge);
    box(x,y+2,1,h-4,edge);
    box(x+w-1,y+2,1,h-4,edge);
    for(int i=0;i<4;i++)box(x+((i&1)?w-2:1),y+((i&2)?h-2:1),1,1,edge);
}
static void panel(int x,int y,int w,int h,int down){
    window_frame(x,y,w,h,down?0x203755:STEEL,255,0);
    box(x+2,y+1,w-4,1,down?NAVY:0x6485a3);
    box(x+1,y+2,1,h-4,down?NAVY:0x6485a3);
    box(x+2,y+h-3,w-4,2,down?STEEL:0x1b314d);
    box(x+w-3,y+2,2,h-5,down?STEEL:0x1b314d);
}
static void button(int x,int y,int w,int h,const char *s,int id){
    panel(x,y,w,h,pressed==id);
    label(x+4,y+(h-18)/2,w-8,.51f,s,WHITE,1);
}
static const char *weapon_name(int slot){
    static const char *names[]={"Mega Buster","Normal Arm","Machine Buster","Powered Buster",
        "Drill Arm","Grenade Arm","Spread Buster","Vacuum Arm","Active Buster","Blade Arm",
        "Grand Grenade","Splash Mine","Shield Arm","Shining Laser"};
    return slot>=0&&slot<14?names[slot]:"Special Weapon";
}
static void rail(void){
    static const char *names[]={[STATUS]="Status",[MAP]="Map",[EQUIP]="Equip",[FINDS]="Finds",[OPTIONS]="Options"};
    for(int i=0;i<5;i++){
        int y=4+i*47;
        int selected=i==(tab==REPORT?OPTIONS:tab);
        if(selected)window_frame(4,y,55,44,COBALT,255,1);
        else window_frame(4,y,55,44,pressed==i+1?STEEL:NAVY,222,0);
        if(selected){
            box(10,y+5,1,9,WHITE);
            box(7,y+9,7,1,WHITE);
            box(9,y+8,3,3,WHITE);
        }
        label(7,y+25,49,.46f,names[i],selected?WHITE:0xd6e1f0,1);
        if(i==0)sprite(HEAD,18,y,27,27,0,0,64,64);
        if(i==1)symbol(FOLD,16,y,31);
        if(i==2)arm_picture(1,12,y,39,28);
        if(i==OPTIONS)symbol(COG,16,y,30);
        if(i==FINDS)sprite(ITEMS,18,y,27,27,128,32,32,32);
    }
}
static void options_view(void){
    static const char *title[]={"Options","Controls","Display and text","Bottom screen","Software Updates","Recent log","Quit game?"};
    static const char *rows[][5]={{"Screen","8-directional movement","Controls","Display and text","Software Updates"},
        {"Buttons","Movement","Shoulders","Invert camera X","Gyro aim"},
        {"Text speed","Textures","Frame rate","FPS counter","Bottom screen"},
        {"Theme","LIFE and ENERGY","Animate background"}};
    const char *yes[]={"Off","On"},*themes[]={"Blue","Dark","Dim","Off"},*presets[]={"Standard","Swap A/B","Shooter"};
    const char *values[][5]={{g_3ds_widescreen?"Wide 400x240":"Original 320x240",yes[g_3ds_eight_way&&g_3ds_modern_move],">",">",notify_updates?"On >":"Off >"},
        {presets[g_3ds_btn_preset],g_3ds_modern_move?"Camera":"Classic",g_3ds_shoulder_mode?"Strafe":(g_3ds_is_n3ds?"Orbit":"Lock/Center"),yes[g_3ds_cstick_inv_x],yes[g_3ds_gyro_aim]},
        {g_3ds_fast_text?"Fast":"Normal",g_3ds_smooth_tex?"Smooth":"Sharp",g_3ds_60fps?"60 FPS":"30 FPS",yes[g_3ds_show_fps],">"},
        {themes[g_3ds_ui_theme],yes[bottom_gauges],yes[bottom_motion]}};
    if(page==HOME)button(68,4,73,29,"Quit",95);
    else label(68,7,159,.56f,title[page],WHITE,0);
    if(page==HOME)button(147,4,89,29,"Report Bug",73);
    button(240,4,76,29,page?"Back":"Close",10);
    if(page==QUIT_CONFIRM){
        label(69,70,240,.50f,"Close RockMan3DS?",WHITE,1);
        label(69,106,240,.44f,"Unsaved progress will be lost.",GOLD,1);
        button(66,193,119,40,"Cancel",96);
        button(191,193,123,40,"Quit game",97);
        return;
    }
    if(page==LOG_VIEW){
        for(int i=0;i<9;i++)label(67,39+i*16,245,.39f,g_log_ring[(g_log_head+LOG_RING_LINES-9+i)%LOG_RING_LINES],WHITE,0);
        button(66,193,248,40,"Export full session log",22);
        return;
    }
    if(page==UPDATES){
        char s[128];
        snprintf(s,sizeof(s),ui_tr("Installed   %s"),UI_VERSION);
        label(69,39,240,.46f,s,SILVER,0);
        int unavailable=!checking && update_result==UPDATE_UNAVAILABLE;
        if(unavailable && latest.revision)snprintf(s,sizeof(s),"Last seen   %s r%u",latest.tag,latest.revision);
        else if(latest.revision)snprintf(s,sizeof(s),ui_tr("Latest   %s r%u"),latest.tag,latest.revision);
        else strcpy(s,checking?"Checking...":unavailable?"Check unavailable":"Check for updates");
        label(69,59,240,.47f,s,update_available()?GOLD:WHITE,0);
        draw_rect(67,82,246,58,17,29,58,211);
        const char *text=latest.revision?latest.notes:ui_tr("Check for release notes. Downloads always require confirmation.");
        if(unavailable){
            switch(network_status){
                case NET_DNS: text="Could not find the update site. Check Wi-Fi and DNS, then retry."; break;
                case NET_CONNECT: text="Could not reach the update site. Check Wi-Fi and try again."; break;
                case NET_TLS: text="Secure connection failed. Check the system date and time, then retry."; break;
                case NET_CANCEL: text="Check interrupted. Tap Check now to retry."; break;
                case NET_SERVICE: text="Network service unavailable. Try again after restarting the game."; break;
                default: text="The update site returned an incomplete or invalid reply. Try again later."; break;
            }
        }
        if(confirm_download)text=ui_tr("Save a verified copy to the updates folder? Nothing will be installed.");
        for(int i=0;i<3 && *text;i++){
            int len=0,space=0;
            while(len<60 && text[len]){
                if(text[len]==' ')space=len;
                s[len]=text[len];s[len+1]=0;
                if(measure_text(.43f,s)>232)break;
                len++;
            }
            if(text[len]&&space)len=space;
            memcpy(s,text,len);s[len]=0;
            label(74,85+17*i,232,.37f,s,WHITE,0);
            text+=len;if(*text==' ')text++;
        }
        if(confirm_download){
            package_name(s,sizeof(s),&latest,envIsHomebrew());
            label(68,154,244,.46f,s,GOLD,1);
            button(66,193,117,40,"Cancel",93);
            button(191,193,122,40,"Confirm",94);
            return;
        }
        if(update_available()){
            const char *action=update_result==UPDATE_FAILED?"Retry download":
                update_result==UPDATE_STORAGE?"Check SD / Retry":
                update_result==UPDATE_MISMATCH?"Check failed / Retry":
                update_result==UPDATE_EXISTS?"File already exists":"Download";
            if(update_result==UPDATE_EXISTS)label(68,156,244,.46f,action,GOLD,1);
            else button(66,146,247,40,action,92);
        }else{
            const char *state=checking?(download_job?"Downloading...":"Checking..."):
                update_result==UPDATE_SAVED?"Saved in /3ds/RockMan3DS/updates/":
                unavailable?"":latest.revision?"Up to date":"";
            label(68,155,244,.43f,state,MINT,1);
        }
        button(66,193,117,40,notify_updates?"Alerts on":"Alerts off",90);
        if(report_sending)label(191,202,122,.40f,"Sending report...",GOLD,1);
        else if(!checking)button(191,193,122,40,"Check now",91);
        return;
    }
    if(page==BOTTOM){
        extern int psx_language_pack(void);
        if(psx_language_pack()>0){
            label(70,166,239,.46f,"Language pack active",MINT,0);
            label(70,191,239,.42f,"Pack files take priority over mods.",WHITE,0);
        }
    }
    int y=36;
    for(int i=0;i<(page==BOTTOM?3:5);i++){
        if(page==VIDEO && i==2 && !g_3ds_is_n3ds)continue;
        if(page==CONTROLS && i==4){
            panel(65,y,121,37,pressed==15);
            panel(190,y,125,37,pressed==64);
            label(70,y+9,111,.45f,g_3ds_gyro_aim?"Gyro on":"Gyro off",WHITE,1);
            label(195,y+9,115,.43f,g_3ds_lockon_toggle?"Lock: toggle":"Lock: hold",WHITE,1);
            continue;
        }
        int id=11+(y-36)/40;
        int submenu=(page==HOME && i>=2)||(page==VIDEO && i==4);
        int w=page==HOME?(i==0?129:53):page==BOTTOM?65:94;
        draw_rect(68,y+1,244,36,17,29,58,pressed==id?247:169);
        label(75,y+8,submenu?205:230-w,.51f,rows[page][i],WHITE,0);
        if(submenu){
            for(int j=0;j<8;j++){
                box(294+j,y+10+j,3,2,pressed==id?MINT:WHITE);
                box(294+j,y+24-j,3,2,pressed==id?MINT:WHITE);
            }
        }else{
            panel(310-w,y+3,w,32,pressed==id);
            label(314-w,y+9,w-8,.47f,values[page][i],WHITE,1);
        }
        y+=40;
    }
}
static void report_view(void){
    char s[112];
    label(68,6,162,.52f,report_sending?"Sending...":report_screen==REPORT_REVIEW?"Review report":"Report Bug",WHITE,0);
    if(!report_sending)button(240,4,76,29,"Back",74);
    if(report_screen==REPORT_HOME){
        label(68,39,119,.44f,UI_VERSION,SILVER,0);
        label(68,60,117,.44f,console_name(),WHITE,0);
        snprintf(s,sizeof s,"Stage %02X / %02X",Game_work.stage_no,Game_work.area_no);
        label(68,81,117,.41f,s,WHITE,0);
        label(68,105,117,.40f,"GitHub Issues >",SILVER,0);
        box(200,33,110,110,WHITE);
        int scale=100/ISSUE_QR_SIZE;
        int offset=(110-scale*ISSUE_QR_SIZE)/2;
        for(int y=0;y<ISSUE_QR_SIZE;y++)for(int x=0;x<ISSUE_QR_SIZE;x++)
            if(issue_qr[y][x]=='1')box(200+offset+x*scale,33+offset+y*scale,scale,scale,0);
        button(66,146,248,29,REPORT_HOST[0]?"Wi-Fi report":"Prepare report",100);
        label(68,177,244,.37f,export_result>0?"Saved in /3ds/RockMan3DS/":export_result<0?"Save failed. Check SD card.":
            *report_message?report_message:report_unclean?"Last session may have ended early.":"No automatic uploads.",GOLD,1);
        button(65,195,127,40,"Export report",20);button(196,195,119,40,"View log",21);
        return;
    }
    if(report_screen==REPORT_EDIT){
        snprintf(s,sizeof s,"Model   %s%s",report_console(),report_model<0?" (auto)":"");
        button(66,36,248,30,s,101);
        snprintf(s,sizeof s,"Issue   %s",report_types[report_type]);
        button(66,69,248,30,s,102);
        button(66,102,248,30,*report_desc?"Edit description":"Describe issue",103);
        const char *sessions[]={"No log","Current session","Previous session","2 sessions ago","3 sessions ago","4 sessions ago"};
        snprintf(s,sizeof s,"Log   %s",sessions[report_session+1]);
        button(66,135,248,30,s,104);
        label(68,171,244,.38f,*report_message?report_message:report_unclean?"Previous session may have crashed.":"Tap a row to change it.",GOLD,1);
        button(66,195,248,39,"Review report",105);
        return;
    }
    const char *p=report_payload;
    for(int row=0;*p && row<6*(report_page+1);row++){
        int n=0;
        while(*p && *p!='\n'){
            int bytes=1;
            while((p[bytes]&0xc0)==0x80)bytes++;
            if(n+bytes>=(int)sizeof s)break;
            memcpy(s+n,p,bytes);s[n+bytes]=0;
            if(n && measure_text(.43f,s)>237)break;
            n+=bytes;p+=bytes;
        }
        s[n]=0;
        if(*p=='\n')p++;
        if(row>=6*report_page)label(68,36+16*(row%6),242,.37f,s,WHITE,0);
    }
    report_last=!*p;
    if(report_page)button(66,135,117,30,"Previous",106);
    if(!report_last)button(191,135,122,30,"Next",107);
    label(68,171,244,.37f,*report_message?report_message:
        !REPORT_HOST[0]?"Wi-Fi uploads not configured.":report_last?"Send privately to RockMan3DS?":"Review all pages before sending.",GOLD,1);
    if(!report_sending){
        button(66,195,117,39,"Save locally",109);
        if(REPORT_HOST[0] && report_last)button(191,195,122,39,"Send Wi-Fi",108);
    }
}
/* Both pointers can change during a room load. Resolve the raw PS1
 * address and reject any range outside its backing storage. */
static const uint8_t *map_range(uintptr_t p,uintptr_t base,size_t size,size_t bytes){
    if(p>=0x80000000u && p<0x80200000u)p=(uintptr_t)g_psx_ram+(p&0x1fffff);
    if(!bytes || bytes>size || p<base || p-base>size-bytes)return NULL;
    return (const uint8_t*)p;
}
static void map_view(void){
    int local=(D_80098004&2)!=0;
    int stage=Game_work.stage_no,area=Game_work.area_no,scenario=Game_work.sce_no>=9;
    int count=(stage<3||stage==26||Game_work.unk083)?1:2+scenario+local;
    if(map_page>=count)map_page=0;
    char s[64];
    if(count>1)snprintf(s,sizeof(s),"%s    %d / %d",ui_tr(local&&!map_page?"Area Map":"Island Map"),map_page+1,count);else strcpy(s,"Area Map");
    label(67,5,245,.54f,s,WHITE,0);
    int px=-1,py=-1;
    if(local && !map_page){
        if((unsigned)D_80098794<64){
            AREA_ENT *e=&D_8008D19C[D_80098794];
            int w=e->width,h=e->height;
            const uint8_t *cells=map_range((uint32_t)D_8009878C,(uintptr_t)g_psx_ram,sizeof(g_psx_ram),w*h);
            const uint8_t *hidden=map_range((uintptr_t)D_8009882C,(uintptr_t)D_800BC9B8,sizeof(D_800BC9B8),(w*h+7)/8);
            if(w && h && w*h<=3000 && e->stage_no==stage && e->area_no==area &&
               cells && hidden && e->hidden_4==D_8009882C){
                /* Fit only discovered cells. Never expose hidden room boundaries. */
                int left=w,right=-1,bottom=h,top=-1;
                for(int j=0;j<h;j++)for(int i=0;i<w;i++){
                    if(hidden[(j*w+i)>>3]&(128>>(i&7)))continue;
                    if(i<left)left=i;
                    if(i>right)right=i;
                    if(j<bottom)bottom=j;
                    if(j>top)top=j;
                }
                if(right<0){left=bottom=0;right=w-1;top=h-1;}
                float scale=fminf(24.f,fminf(230.f/(right-left+1),150.f/(top-bottom+1)));
                float ox=190-scale*(left+right+1)/2,oy=111+scale*(bottom+top+1)/2;
                for(int j=0;j<h;j++)for(int i=0;i<w;i++){
                    int k=j*w+i;
                    if(hidden[k>>3]&(128>>(i&7)))continue;
                    int tile=cells[k];
                    if(tile>19)tile=0;
                    int u=tile%10;
                    if(u<2)u=1-u;
                    sprite(GAUGE,ox+i*scale,oy-(j+1)*scale,scale,scale,1+8*u,129+8*(tile/10),6,6);
                }
                px=ox+(((Player_work[0].pos.vx-e->x)>>9)+.5f)*scale;
                py=oy-(((Player_work[0].pos.vz-e->z)>>9)+.5f)*scale;
            }
        }
    }else if(stage>=3 && stage!=26 && !Game_work.unk083){
        int index=map_page-local+scenario*2;
        if(index!=map_asset && map_asset!=-2-index){
            static const char *names[]={"MAP_A1","MAP_A2","MAP_B1","MAP_B2","MAP_B3"};
            UiTim *tmp=malloc(sizeof(*tmp));
            if(tmp && art_read(tmp,names[index],0,1) && art_upload(WORLD,tmp,NULL))map_asset=index;
            else map_asset=-2-index;
            free(tmp);
        }
        if(map_asset==index){
            sprite(WORLD,102,28,176,165,0,0,256,240);
            int id=stage;
            if(stage==3||stage==27)id=area<3?area:3;
            if(stage==15)id=6;
            if(stage==19)id=10;
            if(stage==28)id=8;
            if(stage!=23 && stage!=29 && (unsigned)id<31){
                px=102+map_cursor_pos[id].vx*176/256;
                py=28+map_cursor_pos[id].vy*165/240;
            }
        }
    }
    if(px>=69 && px<=310 && py>=31 && py<=190){
        float a=-Player_work[0].ang.vy*.0015339808f;
        for(int i=-4;i<=6;i++){
            int r=(7-i)/3;
            box(px+roundf(sinf(a)*i)-r,py+roundf(cosf(a)*i)-r,2*r+1,2*r+1,i<0?0xe34d25:GOLD);
        }
    }else if((local&&!map_page)||stage<3||stage==26||Game_work.unk083||map_asset<0)
        label(67,100,243,.47f,"No map for this area",WHITE,1);
    if(count>1){
        button(65,198,80,37,"Prev",41);button(149,198,80,37,"Locate",42);button(233,198,82,37,"Next",43);
    }else label(66,206,247,.52f,stage_display_name(stage),WHITE,1);
}
static void percent_text(char *s,size_t size){
    int n=completion_tenths(overall);
    if(n%10)snprintf(s,size,"%d.%d%%",n/10,n%10);
    else snprintf(s,size,"%d%%",n/10);
}
static int progress_width(int width){
    if(!overall.total || !overall.limit)return 0;
    int pixels=width*overall.total/overall.limit;
    return pixels?pixels:1;
}
static void completion_bar(int x,int y,int w){
    box(x,y,w,10,0x729be2);
    box(x+1,y+1,w-2,8,0x244887);
    if(overall.total)box(x+1,y+1,progress_width(w-2),8,0x32efc0);
}
static const char *const find_labels[FIND_TYPES]={
    "Buster parts","Materials","Gear and keys","Items","Zenny caches"
};
static void find_icon(int type,int x,int y){
    static const uint8_t tiles[FIND_TYPES][2]={{4,0},{3,0},{0,1},{0,2},{4,1}};
    sprite(ITEMS,x,y,20,20,tiles[type][0]*32,tiles[type][1]*32,32,32);
}
static void finds_view(void){
    char s[64];
    button(229,4,84,29,world_view?"Area":"Overall",76);
    if(world_view){
        label(69,5,155,.60f,"Completion",WHITE,0);
        draw_rect(68,40,245,154,17,29,58,206);
        snprintf(s,sizeof(s),"%d / %d",overall.total,overall.limit);
        label(78,46,128,.56f,s,WHITE,0);
        percent_text(s,sizeof(s));
        label(246,46,57,.56f,s,MINT,1);
        completion_bar(78,71,225);
        static const char *types[CHECK_GROUPS]={
            "Hidden finds","Buster parts","Special weapons","Materials","Gear and keys",
            "Side quests","Donations","Mini-games","Max upgrades","Story"
        };
        int first=world_view==1?0:5;
        for(int i=first;i<first+5;i++){
            int y=84+(i-first)*21;
            int done=overall.done[i],limit=check_limits[i];
            if(i==PARTS_WORLD)limit+=overall.limit-GLOBAL_TOTAL;
            label(78,y,154,.48f,types[i],WHITE,0);
            snprintf(s,sizeof(s),"%d / %d",done,limit);
            label(235,y,68,.48f,s,done==limit?MINT:SILVER,1);
        }
        label(69,205,103,.46f,world_view==1?"Page 1 / 2":"Page 2 / 2",SILVER,1);
        button(182,199,131,35,world_view==1?"More":"Previous",77);
        return;
    }
    label(69,5,155,.59f,stage_display_name(Game_work.stage_no),WHITE,0);
    if(!progress.total){
        draw_rect(68,41,245,139,17,29,58,195);
        label(78,92,225,.49f,"No tracked finds in this area",SILVER,1);
        return;
    }
    draw_rect(68,36,245,151,17,29,58,206);
    label(77,39,162,.50f,"Room finds in area",WHITE,0);
    snprintf(s,sizeof(s),"%d / %d",progress.found,progress.total);
    label(239,38,66,.54f,s,MINT,1);
    box(77,62,226,4,STEEL);
    if(progress.found)box(77,62,226*progress.found/progress.total,4,MINT);
    for(int i=0;i<FIND_TYPES;i++){
        int y=70+i*23;
        int total=progress.available[i],found=progress.collected[i];
        if(total>found){
            draw_rect(71,y,239,21,38,78,140,pressed==80+i?245:112);
            for(int j=0;j<4;j++){
                box(298+j,y+6+j,2,2,MINT);
                box(298+j,y+13-j,2,2,MINT);
            }
        }
        find_icon(i,76,y);
        label(103,y+1,140,.48f,find_labels[i],total?WHITE:SILVER,0);
        snprintf(s,sizeof(s),"%d / %d",found,total);
        label(238,y+1,54,.48f,s,!total?SILVER:found==total?MINT:WHITE,1);
    }
    button(68,193,117,41,"Rooms",67);
    if(progress.total>progress.found)button(192,193,121,41,"Next find",75);
    else label(193,202,118,.49f,"All found",MINT,1);
}
/* Resolve item text just as the original pickup dialogue does. Accept
 * either a relocated RAM pointer or its original PS1 address. */
static void reward_name(int k,char out[48]){
    uint32_t v=finds.value[k];
    if(finds.money[k]){snprintf(out,48,ui_tr("%lu Zenny"),(unsigned long)v);return;}
    if(v<128){
        uintptr_t p=(uintptr_t)D_8008CBA4[v],base=(uintptr_t)g_psx_ram;
        if(p>=0x80000000u && p<0x80200000u)p=base+(p&0x1fffff);
        if(p>=base && p-base<=sizeof(g_psx_ram)-48 && find_text(out,(const uint8_t*)p,48))return;
    }
    snprintf(out,48,ui_tr("Item %u"),(unsigned)v);
}
static void room_view(void){
    char s[64];
    int here=find_room==Game_work.area_no;
    FindCount c=count_finds(&finds,Game_work.stage_no,find_room,Sce_flag);
    label(68,7,167,.56f,stage_display_name(Game_work.stage_no),WHITE,0);
    button(243,4,72,33,"Back",68);
    snprintf(s,sizeof(s),ui_tr("Room %02d    %d / %d found"),find_room,c.room_total-c.left,c.room_total);
    if(!c.room_total)snprintf(s,sizeof(s),ui_tr("Room %02d"),find_room);
    label(69,46,156,.47f,s,WHITE,0);
    if(here)label(227,46,85,.45f,"You are here",MINT,1);
    else button(228,41,87,32,"My room",72);
    int n=0;
    for(int i=0;i<128;i++)if(finds.rooms[i]&(1u<<find_room)){
        int row=n++-find_page*4;
        if(row<0 || row>=4)continue;
        int y=78+row*28;
        int taken=Sce_flag[(0x400+i)>>3]&(128>>(i&7));
        static const char *sources[]={"Hidden","Chest","Box"};
        int type=find_type(&finds,i);
        char reward[48];
        if(taken)reward_name(i,reward);
        draw_rect(68,y,245,26,17,29,58,191);
        find_icon(type,72,y+3);
        label(96,y+4,110,.45f,taken?reward:find_labels[type],taken?MINT:WHITE,0);
        label(210,y+5,50,.40f,sources[finds.source[i]],SILVER,1);
        if(taken)label(261,y+5,49,.42f,"Found",MINT,1);
        else{
            snprintf(s,sizeof(s),"%d / %d",c.collected[type],c.available[type]);
            label(261,y+5,49,.42f,s,SILVER,1);
        }
    }
    if(!c.room_total){
        draw_rect(68,80,245,104,17,29,58,172);
        label(76,90,228,.49f,"No tracked finds here",WHITE,1);
        int next=next_room_with_finds();
        if(next>=0){
            FindCount other=count_finds(&finds,Game_work.stage_no,next,Sce_flag);
            snprintf(s,sizeof(s),ui_tr("Room %02d    %d left"),next,other.left);
            label(76,121,228,.53f,s,MINT,1);
            snprintf(s,sizeof(s),ui_tr("%d left in this area"),progress.total-progress.found);
        }else strcpy(s,"All tracked finds collected");
        label(76,151,228,.45f,s,SILVER,1);
    }
    button(66,196,70,39,find_page?"Earlier":"Prev",69);
    if(progress.total>progress.found)button(141,196,96,39,"Next find",70);
    else label(141,205,96,.49f,"All found",MINT,1);
    button(242,196,73,39,(find_page+1)*4<c.room_total?"More":"Next",71);
}
static void status_gauge(int y,const char *name,int value,int max,int energy){
    char s[32];
    int unlimited=energy && max==0x7fff;
    if(value<0)value=0;
    if(value>max && max>0)value=max;
    label(77,y,59,.43f,name,SILVER,0);
    box(139,y+4,116,10,0x080f21);
    int fill=max>0?(unlimited?112:112*value/max):0;
    if(fill>0)box(141,y+6,fill,6,energy?0x5dd5e6:GOLD);
    for(int i=1;i<8;i++)box(140+14*i,y+5,1,8,NAVY);
    if(max<=0)strcpy(s,"None");
    else if(unlimited)strcpy(s,"Infinite");
    else if(energy)snprintf(s,sizeof(s),"%d%%",100*value/max);
    else snprintf(s,sizeof(s),"%d/%d",value,max);
    label(258,y,49,.43f,s,WHITE,1);
}
static void objective_view(void){
    char text[88];
    int y=bottom_gauges?147:121;
    int top=bottom_gauges?148:132;
    draw_rect(68,y,245,192-y,17,29,58,195);
    label(77,top,157,.47f,"Current Objective",MINT,0);
    if(g_3ds_show_fps)snprintf(text,sizeof(text),ui_tr("%d.%d FPS"),g_3ds_fps_x10/10,g_3ds_fps_x10%10);
    else snprintf(text,sizeof(text),ui_tr("Room %02u"),Game_work.area_no);
    label(238,top+2,69,.41f,text,SILVER,1);
    if(Game_work.stage_no==0)
        strcpy(text,"Escape the ruins");
    else if(progress.left)snprintf(text,sizeof(text),ui_tr("Search Room %02u for hidden items"),Game_work.area_no);
    else snprintf(text,sizeof(text),ui_tr("Explore %s"),ui_tr(stage_display_name(Game_work.stage_no)));
    label(77,top+19,227,.49f,text,WHITE,0);
}
static void status_view(void){
    PL_WORK *pl=Player_work;
    char s[64];
    int w=pl->weapon_right_no;
    symbol(PIN,66,2,23);
    label(91,2,122,.59f,stage_display_name(Game_work.stage_no),WHITE,0);
    /* GAUGE's complete framed counter and Sub_screen_basic_param_set_sub
     * digits, with the original seven-pixel advance. */
    snprintf(s,sizeof(s),ui_tr("%lu"),(unsigned long)Game_work.money);
    if(art[GAUGE].data){
        sprite(GAUGE,217,6,96,16,0,176,96,16);
        int n=strlen(s);
        if(n<=6){
            for(int i=0;i<n;i++)sprite(GAUGE,263+7*(6-n+i),10,8,8,96+8*(s[i]-'0'),176,8,8);
        }else label(260,6,46,.4f,s,WHITE,1);
    }else label(217,4,96,.48f,s,GOLD,1);
    window_frame(68,29,245,bottom_gauges?113:86,NAVY,199,0);
    int swap=pl->tbl_sel!=0 && pl->unk44E>0;
    arm_picture(w,73,31,41,31);
    label(117,36,swap?90:137,.55f,weapon_name(w),WHITE,0);
    if(swap)button(211,32,47,30,"Swap",60);
    sprite(ITEMS,261,34,25,25,64,64,32,32);
    snprintf(s,sizeof(s),"%u",Game_work.unk07C);
    label(286,37,22,.49f,s,WHITE,1);
    percent_text(s,sizeof(s));
    if(bottom_gauges){
        status_gauge(65,"LIFE",pl->life,pl->life_max,0);
        int sw=energy_slot(pl);
        status_gauge(84,"ENERGY",sw?pl->rec[sw].val:0,sw?Player_weapon_bullet_calc(pl,sw):0,1);
        box(77,105,226,1,STEEL);
        label(77,113,89,.47f,"Completion",WHITE,0);
        completion_bar(168,118,89);
        label(259,111,48,.52f,s,MINT,1);
    }else{
        box(77,66,226,1,STEEL);
        label(77,70,165,.50f,"Completion",WHITE,0);
        label(245,69,60,.52f,s,MINT,1);
        completion_bar(77,95,226);
    }
    objective_view();
    if(psx_can_save_now())panel(69,199,121,35,pressed==65);
    else draw_rect(69,199,121,35,17,29,58,176);
    sprite(HEAD,74,204,31,24,64,0,64,44);
    label(110,206,76,.50f,psx_can_save_now()?"Call Data":"Data busy",WHITE,0);
    panel(203,199,108,35,pressed==66);
    symbol(TARGET,211,204,24);
    label(240,207,65,.48f,"Center",WHITE,0);
}
static void content(int mode){
    if(tab==OPTIONS){options_view();return;}
    if(tab==REPORT){report_view();return;}
    if(mode==MENU || mode==INVENTORY){
        const char *categories[]={"Equipment","Menu","Items","Key Items","Buster Parts","Special Weapons","Options","Confirm","Return"};
        int cat=mode==INVENTORY?Sub_screen_work.routine_0:1;
        label(68,15,240,.64f,categories[cat<9?cat:0],WHITE,1);
        label(68,48,240,.43f,"Choose on the upper screen",SILVER,1);
        const char *keys[]={"Left","Up","Right","Back","Down","OK","L","Start","R"};
        for(int i=0;i<9;i++){
            int x=68+i%3*83,y=83+i/3*50;
            button(x,y,78,44,keys[i],30+i);
        }
    }else if(mode!=PLAY){
        label(67,66,245,.68f,mode==TITLE?"RockMan3DS":mode==TALK?"Dialogue":"Cutscene",WHITE,1);
        if(mode==TITLE)label(68,104,242,.45f,UI_VERSION,SILVER,1);
        button(92,176,196,46,mode==MOVIE?"Skip":mode==TALK?"Next":"Start",40);
    }else if(tab==FINDS){if(find_open)room_view();else finds_view();}
    else if(tab==MAP)map_view();
    else if(tab==EQUIP){
        const char *names[]={"Buster Parts","Special Weapons","Items"};
        for(int i=0;i<3;i++){
            int y=10+45*i;
            if(i==2){
                panel(65,y,123,42,pressed==52);
                panel(192,y,123,42,pressed==53);
                sprite(ITEMS,70,y+5,32,32,64,64,32,32);
                sprite(ITEMS,195,y+5,32,32,0,32,32,32);
                label(106,y+11,76,.5f,"Items",WHITE,0);
                label(229,y+11,81,.45f,"Key Items",WHITE,0);
                continue;
            }
            panel(65,y,250,42,pressed==50+i);
            arm_picture(i?Player_work[0].tbl_sel:1,69,y+4,45,33);
            label(119,y+10,171,.53f,names[i],WHITE,0);label(291,y+10,19,.5f,">",WHITE,0);
        }
        box(68,155,244,1,0x7084a2);
        arm_picture(Player_work[0].weapon_right_no,71,162,86,63);
        label(162,169,147,.43f,"Equipped",MINT,0);
        label(162,191,147,.54f,weapon_name(Player_work[0].weapon_right_no),WHITE,0);
    }else status_view();
}
