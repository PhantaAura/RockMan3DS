#pragma once
#include "code_8005C258.h"
enum { STATUS, MAP, EQUIP, OPTIONS, REPORT };
enum { HOME, CONTROLS, VIDEO, UPDATES, LOG_VIEW };
enum { TITLE, MOVIE, PLAY, MENU, TALK, INVENTORY };
static int touch_look;
static int tab,page,map_page,request,request_age,origin=-1,pressed=-1;
static int start_x,start_y,last_x,last_y,drag,ticks;
extern int psx_mc_take_notice(void);
static int save_status, notice_frames;
int psx_ui_modal(void){return tab==OPTIONS || tab==REPORT;}
int psx_touch_submenu(void){
    int category=request;
    request=request_age=0;
    return category;
}
static int current_ui_mode(void){
    if(Game_work.routine_0==4)return INVENTORY;
    if(Game_work.routine_0!=3)return Game_work.routine_0<3?TITLE:MENU;
    if(Scene_work.unk00 || Game_work.stage_no==1 || Game_work.stage_no==7)return MOVIE;
    if(Game_work.routine_1!=2 || Moji_flag || D_80098910.active_0)return Moji_flag?TALK:MENU;
    return PLAY;
}
static int hit(int x,int y,int mode){
    if(g_3ds_ui_theme==3 && !psx_ui_modal())return 99;
    if(x<4 || y<4 || x>=316 || y>=236)return -1;
    if(x<60)return 1+(y-4)/47;
    if(x<64)return -1;
    if(tab==OPTIONS){
        if(y<35)return 10;
        if(page==UPDATES)return y>=192?11:-1;
        int row=(y-35)/40;
        if(page==CONTROLS && row==4 && x>=189)return 64;
        return row<5?11+row:-1;
    }
    if(tab==REPORT)return y>=195?(x<195?20:21):-1;
    if(mode==INVENTORY || mode==MENU){
        if(y<81)return -1;
        if(y<131)return x<148?30:x<232?31:32;
        if(y<181)return x<148?33:x<232?34:35;
        return x<148?36:x<232?37:38;
    }
    if(mode!=PLAY)return y>=174 && y<=224 && x>=90 && x<290?40:-1;
    if(tab==MAP)return y>=197?(x<148?41:x<232?42:43):-1;
    if(tab==EQUIP){
        if(y<10 || y>=145)return -1;
        if(y>=100 && x>=191)return 53;
        return 50+(y-10)/45;
    }
    if(y<30)return -1;
    if(y<65 && x>=69 && Player_work[0].tbl_sel && Player_work[0].unk44E>0)return 60;
    if(y<196)return 61;
    return x<194?65:x>=200?66:-1;
}
static void option_press(int row){
    if(page==LOG_VIEW){tab=REPORT;page=HOME;return;}
    if(page==VIDEO && !g_3ds_is_n3ds && row>=2){if(row==4)return;row++;}
    if(row<0){if(page)page=HOME;else tab=STATUS;return;}
    if(page==HOME){
        switch(row){
            case 0:g_3ds_widescreen^=1;break;
            case 1:g_3ds_eight_way=!(g_3ds_modern_move && g_3ds_eight_way);g_3ds_modern_move=1;break;
            case 2:page=CONTROLS;return;
            case 3:page=VIDEO;return;
            case 4:page=UPDATES;return;
        }
    }else if(page==CONTROLS){
        switch(row){
            case 0:g_3ds_btn_preset=(g_3ds_btn_preset+1)%3;break;
            case 1:g_3ds_modern_move^=1;break;
            case 2:g_3ds_shoulder_mode^=1;break;
            case 3:g_3ds_cstick_inv_x^=1;break;
            case 4:g_3ds_gyro_aim^=1;break;
        }
    }else if(page==VIDEO){
        switch(row){
            case 0:g_3ds_fast_text^=1;break;
            case 1:g_3ds_smooth_tex^=1;break;
            case 2:if(g_3ds_is_n3ds)g_3ds_60fps^=1;break;
            case 3:g_3ds_show_fps^=1;break;
            case 4:g_3ds_ui_theme=(g_3ds_ui_theme+1)%4;break;
        }
    }else if(page==UPDATES){
        notify_updates^=1;
        if(notify_updates)check_updates();
    }
    psx_settings_save();
}
static uint16_t touch_event(int held,int down,int up,int x,int y){
    int mode=current_ui_mode();
    static int tap_wait;
    if(tap_wait>0)--tap_wait;
    if(mode!=PLAY || tab!=STATUS)tap_wait=0;
    if(request && Game_work.routine_0!=4 && (++request_age>3 || mode!=PLAY))request=0;
    if(mode!=PLAY && (tab==MAP || tab==EQUIP))tab=STATUS;
    if(down){
        origin=mode;pressed=hit(x,y,mode);
        start_x=last_x=x;start_y=last_y=y;ticks=drag=0;
    }
    if(origin!=mode){pressed=origin=-1;return 0;}
    if(held){
        ++ticks;
        if(abs(x-start_x)+abs(y-start_y)>=8 || hit(x,y,mode)!=pressed)drag=1;
        if(drag && (pressed==61 || pressed==60)){
            g_3ds_touch_cam_dx+=x-last_x;
            g_3ds_touch_cam_dy+=y-last_y;
        }
        last_x=x;last_y=y;
        if(!drag && ticks>=4){
            if(pressed==61 && ticks>=12 && !g_3ds_lockon_toggle)return PAD_R2;
        }
    }
    if(!up)return 0;
    int b=pressed;
    pressed=origin=-1;
    if(drag || b<0){tap_wait=0;return 0;}
    if(b==61){
        if(ticks>=12){
            if(g_3ds_lockon_toggle)g_3ds_lockon_latched^=1;
        }else if(tap_wait){
            tap_wait=0;
            touch_look^=1;
            return 0;
        }else tap_wait=10;
        return 0;
    }
    tap_wait=0;
    if(b==99){g_3ds_ui_theme=0;psx_settings_save();return 0;}
    if(b<=5){
        if((b==2||b==3)&&mode!=PLAY)return 0;
        tab=b-1;page=HOME;map_page=0;export_result=0;
    }else if(b<=15)option_press(b-11);
    else if(b==20)export_result=export_report()?1:-1;
    else if(b==21){tab=OPTIONS;page=LOG_VIEW;}
    else if(b>=30 && b<=38){
        static const uint16_t keys[]={PAD_LEFT,PAD_UP,PAD_RIGHT,PAD_TRIANGLE,PAD_DOWN,PAD_CROSS,PAD_L1,PAD_START,PAD_R1};
        return keys[b-30];
    }else if(b==40)return mode==TALK?PAD_CROSS:PAD_START;
    else if(b>=41 && b<=43){
        int count=Game_work.sce_no<9?2:3;
        if(D_80098004&2)++count;
        map_page=b==42?0:(map_page+count+(b==41?-1:1))%count;
    }else if(b>=50 && b<=53){
        static const int choices[]={4,5,2,3};
        request=choices[b-50];request_age=0;
        return PAD_START;
    }else if(b==60)g_3ds_swap_arm_req=1;
    else if(b==64){g_3ds_lockon_toggle^=1;g_3ds_lockon_latched=0;psx_settings_save();}
    else if(b==65 && psx_can_save_now())g_3ds_data_save_req=1;
    else if(b==66)g_ui_center=1;
    return 0;
}

uint16_t psx_botui_handle_touch(int held,int down,int up,int x,int y){
    uint16_t action=touch_event(held,down,up,x,y);
    if(tab!=STATUS || current_ui_mode()!=PLAY || g_ui_center || g_3ds_data_save_req ||
       g_3ds_swap_arm_req || (action&PAD_R2) || g_3ds_lockon_latched)touch_look=0;
    return action|(touch_look?PAD_L2:0);
}
