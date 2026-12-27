#pragma once
#include <math.h>
/* Small interface symbols at 2x, filtered down with the same sampler as the art. */
enum {FOLD, COG, BUG, RADIO, TARGET, EYE, LOCK, PIN};
static unsigned symbol_pixel(int symbol,int x,int y) {
    unsigned ink=0x111d3aff, slate=0x365879ff, paper=0xfff8e4ff,light=0xa7b7cbff;
    int a=abs(x),b=abs(y),r=x*x+y*y;
    if(symbol==FOLD){
        x+=y/6;
        if(abs(x)>26)return 0;
        int d=x<-9?x+26:x<9?9-x:x-9;
        int h=abs(y+4-d/2);
        if(h>18)return 0;
        if(h>=15||abs(x)>23||abs(abs(x)-9)<2)return ink;
        if(abs(x+16)<4&&abs(y+5)<4)return 0xd1703cff;
        if(y==d/2+1)return light;
        return abs(x)<9?0xc8c1acff:paper;
    }
    if(symbol==COG){
        if(r<49)return 0;
        float t=cosf(8*atan2f(y,x));
        int edge=t>0?26:20;
        if(r>edge*edge)return 0;
        if(r<100||r>(edge-3)*(edge-3))return ink;
        return y<-8?0xf0f2f5ff:light;
    }
    if(symbol==BUG){
        ink=light;paper=0x111d3aff;
        if(y<-13 && abs(a+y+7)<3 && a<15)return ink;
        if(a<11 && y<-6 && y>=-17)return ink;
        if(a<=15 && y>=-6 && (y<9||x*x+(y-9)*(y-9)<225))
            return a<2&&y>0?paper:ink;
        if(a<24 && (b<2||abs(b-a+6)<2))return ink;
    }
    if(symbol==TARGET||symbol==LOCK){
        ink=0xf0f2f5ff;
        if(symbol==LOCK && a<23 && b<22 && (a>=19||b>=18) && a>10&&b>9)return ink;
        if(symbol==TARGET && ((a<3&&b<28)||(b<3&&a<28)) && r>100)return ink;
        if((r>=(symbol==TARGET?225:81)&&r<=(symbol==TARGET?361:169))||r<25)return ink;
    }
    if(symbol==EYE){
        int h=15-x*x/36;
        if(a>24||h<0)return 0;
        if(b<=h)return b>h-5||r<66?ink:paper;
    }
    if(symbol==RADIO){
        if((x+10)*(x+10)+(y+23)*(y+23)<35)return r>0?0xe1782aff:ink;
        if(abs(x+10)<3&&y<-7&&y>-20)return ink;
        if(a<=23 && y>=-9 && y<=23){
            if(a>19||y<-5||y>19)return ink;
            if(a<13 && y>=0 && y<=14)return a<10&&y>=3&&y<=11?0x70af99ff:ink;
            return y<3?light:slate;
        }
    }
    if(symbol==PIN){
        int q=x*x+(y+8)*(y+8);
        if(q<28)return 0;
        if(q<200||(y>=-3&&y<=23&&a<=(23-y)/2))return 0xa7b7cbff;
    }
    return 0;
}
