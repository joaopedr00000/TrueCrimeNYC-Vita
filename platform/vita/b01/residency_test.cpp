// SPDX-License-Identifier: MIT
#include "residency.h"
#include <cstdlib>
using namespace tcnyc::vita;
#define C(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1;}}while(0)
int main(){
    Residency<3> cache(100);uint64_t k=0;
    C(cache.insert(1,40,1,3)); C(cache.insert(2,40,2,5));
    C(!cache.insert(3,21,3,6));C(!cache.insert(1,1,3,6));C(cache.used()==80);
    C(!cache.oldest(2,k));C(cache.oldest(3,k)&&k==1);C(!cache.erase(2,3));
    C(cache.touch(1,4,7));C(!cache.touch(1,3,7));C(!cache.erase(1,6));
    C(cache.oldest(6,k)&&k==2);C(cache.erase(2,6));C(cache.insert(3,60,5,9));
    C(cache.used()==100&&cache.peak()==100);C(cache.erase(1,7));C(cache.used()==60);
    TextureResidency textures(kTextureBudget);
    for(uint64_t i=0;i<96;++i) C(textures.insert(i,256*1024,1,2));
    C(!textures.insert(96,256*1024,1,2));
    C(!textures.erase(0,1)); C(textures.erase(0,2));
    C(textures.insert(96,256*1024,2,3));
    Sample s{};C(classify(s)==Bound::Unknown);s.frame_us=40000;s.cpu_us=35000;s.cpu_valid=true;
    C(classify(s)==Bound::CPU);s.gpu_us=35000;C(classify(s)==Bound::CPU);
    s.gpu_valid=true;C(classify(s)==Bound::Mixed);s={};s.vram_rejected=true;C(classify(s)==Bound::VMEM);
    s={};s.frame_us=32000;s.cpu_valid=s.gpu_valid=s.io_valid=true;C(classify(s)==Bound::WithinBudget);
    log_sample(stdout,1,s);std::puts("B02 residency/telemetry checks passed");return 0;
}
