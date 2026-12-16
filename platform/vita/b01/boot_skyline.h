// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace tcnyc::vita {
// A deterministic, native-size front-end plate. Draw once at startup and
// leave the center and the lower corners clear for the game's own menus.
struct MenuSkyline {
    static constexpr int W=960,H=544,water=378;
    static void paint(uint32_t* dst){
        uint32_t seed=2397461;
        auto rnd=[&](int span){
            seed=seed*1664525u+1013904223u;
            return int((seed>>8)%unsigned(span));
        };
        auto rgb=[](int r,int g,int b){
            auto clamp=[](int x){return unsigned(std::clamp(x,0,255));};
            return 0xff000000u|(clamp(r)<<16)|(clamp(g)<<8)|clamp(b);
        };
        auto box=[&](int x,int y,int w,int h,uint32_t c){
            const int left=std::max(0,x),right=std::min(W,x+w);
            if(right<=left)return;
            for(int j=std::max(0,y);j<std::min(H,y+h);++j)
                std::fill(dst+j*W+left,dst+j*W+right,c);
        };
        for(int y=0;y<water;++y)for(int x=0;x<W;++x){
            const int t=y*y/435;
            int haze=std::max(0,240-std::abs(x-702))*std::max(0,180-std::abs(y-284))/600;
            const int n=rnd(5)-2;
            dst[y*W+x]=rgb(9+t/3+haze+n,14+t/9+haze/3+n,28+t/14+haze/9+n);
        }
        for(int i=0;i<180;++i){
            const int x=rnd(W),y=rnd(202),g=35+rnd(48);
            dst[y*W+x]=rgb(g,g+4,g+16);
        }
        for(int i=0;i<225;++i){
            const int y=115+rnd(198),x=rnd(W);
            box(x,y,3+rnd(132),1,rgb(26+y*y/1059,21+y/20,38+y/34));
        }
        auto tower=[&](int x,int y,int w,int tier){
            int base=35-tier*11+rnd(6);
            const int step=3+tier;
            const uint32_t face=rgb(base,base+3,base+13);
            const uint32_t shade=rgb(base-3,base,base+9);
            box(x,y,w,water-y,face);
            box(x,y,w/4,water-y,shade);
            box(x+w/4,y-3,w/3,3,face);
            if(rnd(4)==0)box(x+w/2,y-8,1,9,face);
            for(int j=y+4;j<water-3;j+=step){
                int threshold=2+rnd(4);
                for(int i=x+2;i<x+w-2;i+=step){
                    if(rnd(10)>threshold)continue;
                    int light=12+rnd(53);
                    bool warm=rnd(4)==0;
                    box(i,j,step-2,step-2,warm?rgb(22+light*2,19+light,18+light/2):
                        rgb(base+light/2,base+light*2/3,base+light));
                }
            }
        };
        for(int tier=0;tier<2;++tier){
            for(int x=-4;x<W;){
                const int w=7+rnd(19)+tier*5;
                tower(x,241+tier*24+rnd(81),w,tier);
                x+=w-2+rnd(5);
            }
        }
        auto spire=[&](int x,int top,int w){
            tower(x-w/2,top+56,w,2);
            tower(x-w/3,top+35,w*2/3,2);
            tower(x-w/4,top+18,w/2,2);
            box(x-7,top+6,14,16,0xff141725);
            for(int i=-6;i<=6;i+=3)box(x+i,top+7,2,13,0xffaf6642);
            box(x-3,top-4,6,11,0xff54404a);
            box(x,top-48,1,44,0xff9b8980);
            box(x-1,top-49,3,2,0xffff5040);
        };
        spire(207,110,62);spire(788,153,48);
        for(int x=-8;x<W;){
            int w=14+rnd(46);
            tower(x,294+rnd(58),w,2);x+=w-1;
        }
        box(0,water-7,W,7,0xff0a0b14);
        for(int x=0;x<W;x+=3+rnd(9))box(x,water-6,1+rnd(4),1+rnd(2),rgb(90+rnd(115),64+rnd(86),54+rnd(39)));
        for(int y=water;y<H;++y){
            const int dy=y-water;
            for(int x=0;x<W;){
                int length=1+rnd(5+dy/14);
                int sx=std::clamp(x+rnd(7+dy/4)-3-dy/8,0,W-1);
                int sy=std::clamp(water-4-dy+rnd(15)-7,0,water-1);
                uint32_t c=dst[sy*W+sx];
                int k=(H-y)*(26+rnd(65))/164;
                box(x,y,length,1,rgb(4+int((c>>16)&255)*k/128,7+int((c>>8)&255)*k/128,14+int(c&255)*k/128));
                x+=length;
            }
        }
        // Lower contrast under labels without baking any UI into the plate.
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            auto& c=dst[y*W+x];
            const int k=256-std::clamp(278-std::abs(x-480),0,164);
            c=rgb(int((c>>16)&255)*k/256,int((c>>8)&255)*k/256,int(c&255)*k/256);
        }
    }
};
} // namespace tcnyc::vita
