#pragma once
#include "ui_art.h"
#include "ui_symbols.h"
enum { GAUGE, ARMS, ITEMS, HEAD, WORLD, ART_COUNT };
static C3D_Tex art[ART_COUNT];
static int map_asset=-1;
static bool art_upload(int id,UiTim *tim,const uint32_t *portrait) {
    int n=256;
    C3D_Tex *tex=art+id;
    if(!tex->data) {
        if(linearSpaceFree()<4*1024*1024u+n*n*4u || !C3D_TexInit(tex,n,n,GPU_RGBA8))return false;
        C3D_TexSetFilter(tex,GPU_LINEAR,GPU_LINEAR);
        C3D_TexSetWrap(tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    }
    uint32_t *dst=tex->data;
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        int pal=0;
        if(id==WORLD)pal=-1;
        if(id==GAUGE){
            if(y>=128 && x<80)pal=1;
            if(y>=144 && x<96)pal=2;
            if(y>=176 && y<184 && x>=96 && x<176)pal=2;
            if(y<8 && x>=136 && x<160)pal=5;
            if(x>=192 && y>=136)pal=7;
        }
        if(id==ARMS && y<48 && x>=128 && x<192)pal=1;
        if(id==ITEMS && y>=64)pal=0;
        uint32_t color=portrait?portrait[y*n+x]:art_pixel(tim,x,y,pal);
        if(id==ARMS || id==ITEMS){
            int border=id==ARMS?14:15;
            int col=x/2;
            unsigned packed=tim->pixels[((y/32)*2+col/64)*2048+(y%32)*64+col%64];
            if(((packed>>(4*(x%2)))&15)==(unsigned)border)color=0;
        }
        dst[(y/8*n/8+x/8)*64+morton8(x%8,y%8)]=color;
    }
    C3D_TexFlush(tex);
    return true;
}
static void art_init(void){
    UiTim *tmp=malloc(sizeof(*tmp));
    if(!tmp)return;
    const char *names[]={"GAUGE","SUB_WPN","SUB_KEY"};
    for(int i=0;i<3;i++)
        if(!art_read(tmp,names[i],0,0)||!art_upload(i,tmp,NULL))psx_logf("WARN: UI art %s unavailable",names[i]);
    uint32_t *pixels=calloc(256*256,4);
    if(pixels){
        uint32_t *head=malloc(64*64*4);
        if(head && render_head(head,tmp))
            for(int y=0;y<64;y++)memcpy(pixels+y*256,head+y*64,256);
        free(head);
        /* GAUGE contains Data's face and one ear in palette 5. Cache the
         * original pieces in the free part of the portrait texture. */
        if(art_read(tmp,"GAUGE",0,0)){
            for(int y=0;y<22;y++)for(int x=0;x<22;x++){
                uint32_t c=art_pixel(tmp,191+x,45+y,5);
                if(c){
                    pixels[(y+7)*256+64+x]=c;
                    pixels[(y+7)*256+127-x]=c;
                }
            }
            for(int y=0;y<44;y++)for(int x=0;x<43;x++){
                int dx=x-21,dy=y-22;
                if(dx*dx+dy*dy<=22*22)
                    pixels[y*256+74+x]=art_pixel(tmp,213+x,13+y,5);
            }
        }
        for(int id=0;id<8;id++)for(int y=0;y<64;y++)for(int x=0;x<64;x++)
            pixels[(64+64*(id/4)+y)*256+64*(id%4)+x]=symbol_pixel(id,x-32,y-32);
        art_upload(HEAD,tmp,pixels);
    }
    free(pixels);free(tmp);
}
static void art_exit(void){
    for(int i=0;i<ART_COUNT;i++)if(art[i].data)C3D_TexDelete(art+i);
    memset(art,0,sizeof(art));map_asset=-1;
}
static void sprite(int id,float x,float y,float w,float h,int u,int v,int tw,int th){
    if(!art[id].data)return;
    float n=256;
    bot_emit_quad_raw(x,y,x+w,y+h,(u+.5f)/n,1-(v+.5f)/n,(u+tw-.5f)/n,1-(v+th-.5f)/n,
                      255,255,255,255,255,255,255,255,-3-id);
}
static void arm_picture(int slot,int x,int y,int w,int h){
    int index=(slot>=1 && slot<=13)?slot-1:0;
    sprite(ARMS,x,y,w,h,(index%4)*64+2,index/4*48+2,60,44);
}
static void symbol(int id,int x,int y,int size){
    sprite(HEAD,x,y,size,size,64*(id%4),64+64*(id/4),64,64);
}
