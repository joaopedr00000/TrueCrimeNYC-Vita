// SPDX-License-Identifier: MIT
#include "workload.h"
#include <array>
#include <thread>
#include <cstdio>
using namespace tcnyc::vita;
int main(){
    JobBatch batch(4096);std::array<std::atomic<unsigned>,4096> seen{};for(auto& s:seen)s.store(0);
    std::array<std::thread,4> workers;
    for(auto& w:workers)w=std::thread([&]{uint32_t i;while(batch.claim(i))seen[i].fetch_add(1);});
    for(auto& w:workers)w.join();
    for(auto& s:seen)if(s.load()!=1)return 1;
    uint32_t extra;if(batch.claim(extra))return 2;
    int16_t a[]={32767,-32768,300,-300},b[]={1,-1,-100,100},out[4]{};mix_pcm16(a,b,out,4);
    if(out[0]!=32767||out[1]!=-32768||out[2]!=200||out[3]!=-200)return 3;
    if(bc_bytes(512,512,false,false)!=131072 || bc_bytes(512,512,true,false)!=262144 || bc_bytes(4,4,false,true)!=24 || bc_bytes(0,1,false,true)!=0)return 4;
    std::puts("B01 workload: 4096 jobs exactly once; PCM saturation and BC size checks passed");return 0;
}
