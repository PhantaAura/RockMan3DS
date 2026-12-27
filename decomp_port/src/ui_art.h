/* Read the player's tiled PS1 TIMs directly. No writes to game VRAM. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef UI_ROOT
#define UI_ROOT "sdmc:/3ds/RockMan3DS/"
#endif
typedef struct { uint16_t pal[256]; uint8_t pixels[65536]; } UiTim;
static FILE *art_file(const char *name) {
    char path[160];
    snprintf(path,sizeof(path),UI_ROOT "mods/CDDATA/DAT/%s.BIN",name);
    FILE *f=fopen(path,"rb");
    if (!f) {
        snprintf(path,sizeof(path),UI_ROOT "CDDATA/DAT/%s.BIN",name);
        f=fopen(path,"rb");
    }
    return f;
}
static int art_read(UiTim *t,const char *name,long off,int wide) {
    FILE *f=art_file(name);
    uint32_t h[11];
    unsigned n=wide?65536:32768;
    memset(t,0,sizeof(*t));
    if (!f) return 0;
    int ok=!fseek(f,off,SEEK_SET) && fread(h,sizeof(h),1,f)==1 && h[0]==1 &&
        h[9]==(wide?128:64) && h[10]==256 &&
        !fseek(f,off+256,SEEK_SET) && fread(t->pal,wide?512:256,1,f)==1 &&
        !fseek(f,off+2048,SEEK_SET) && fread(t->pixels,n,1,f)==1;
    fclose(f);
    return ok;
}
static uint32_t art_rgb(unsigned c) {
    if (!c) return 0;
    return ((c&31)<<27)|((c&992)<<14)|((c&31744)<<1)|255;
}
static uint32_t art_pixel(const UiTim *t,int x,int y,int pal) {
    int col=pal<0?x:x/2;
    int tile=(y/32)*(pal<0?4:2)+col/64;
    int z=t->pixels[tile*2048+(y%32)*64+col%64];
    return art_rgb(t->pal[pal<0?z:pal*16+((z>>((x&1)*4))&15)]);
}

/* Project HEAD01 double-buffered FT3/FT4 packets into a cached 64px portrait.
 * The face and hair use different texture pages in INIT_DAT. */
typedef struct {float x,y,z,u,v;} PreviewPoint;
static void portrait_triangle(uint32_t *out,float *depth,UiTim *tex,
                              PreviewPoint a,PreviewPoint b,PreviewPoint c) {
    float dx=b.x-a.x,dy=b.y-a.y,ex=c.x-a.x,ey=c.y-a.y;
    float det=dx*ey-dy*ex;
    if (det>-0.01f && det<0.01f) return;
    for (int y=0;y<64;++y) for (int x=0;x<64;++x) {
        float i=((x-a.x)*ey-(y-a.y)*ex)/det;
        float j=((y-a.y)*dx-(x-a.x)*dy)/det;
        float k=1-i-j;
        if (i<0 || j<0 || k<0) continue;
        int pos=y*64+x;
        float z=a.z*k+b.z*i+c.z*j;
        if (z>=depth[pos]) continue;
        int u=(int)(a.u*k+b.u*i+c.u*j+0.5f);
        int v=(int)(a.v*k+b.v*i+c.v*j+0.5f);
        uint32_t color=art_pixel(tex,u&255,v&255,0);
        if (color) { depth[pos]=z;out[pos]=color; }
    }
}
static int render_head(uint32_t *out,UiTim *tex) {
    FILE *f=art_file("HEAD01");
    if (!f) return 0;
    uint8_t *buf=malloc(0x24f4);
    float *depth=malloc(4096*sizeof(float));
    int ok=buf && depth && !fseek(f,2048,SEEK_SET) && fread(buf,0x24f4,1,f)==1;
    fclose(f);
    if (!ok) goto done;
    memset(out,0,4096*4);
    for (int i=0;i<4096;i++) depth[i]=65536;
    for (int part=0;part<4;part++) {
        if (part<2 && !art_read(tex,"INIT_DAT",124928,0)) {ok=0;break;}
        uint8_t *p=buf+16*part;
        uint32_t addr[3];
        memcpy(addr,p+4,12);
        for(int j=0;j<3;j++) addr[j]-=0x800f7800u;
        if (addr[2]>0x24f4-8u*p[2]) {ok=0;break;}
        for(int q=0;q<2;q++){
            unsigned stride=q?84:68;
            if (!p[q] || addr[q]>0x24f4-stride*p[q]) continue;
            for(int t=0;t<p[q];t++){
                uint8_t *packet=buf+addr[q]+t*stride;
                PreviewPoint v[4];
                int j=0;
                for(;j<3+q;j++){
                    unsigned index=packet[stride-4+j];
                    if (index>=p[2]) break;
                    int16_t xyz[3];
                    memcpy(xyz,buf+addr[2]+8*index,6);
                    v[j]=(PreviewPoint){32+.19f*(.94f*xyz[0]-.34f*xyz[2]),
                        52+.19f*xyz[1],.34f*xyz[0]+.94f*xyz[2],
                        packet[12+j*8],packet[13+j*8]};
                }
                if(j!=3+q)continue;
                portrait_triangle(out,depth,tex,v[0],v[1],v[2]);
                if(q)portrait_triangle(out,depth,tex,v[1],v[2],v[3]);
            }
        }
    }
done:
    free(buf);free(depth);return ok;
}
