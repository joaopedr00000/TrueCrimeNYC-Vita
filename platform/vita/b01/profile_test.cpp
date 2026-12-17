// SPDX-License-Identifier: MIT
#include "cpu/vita_profile.h"
#include <cassert>
#include <cstdio>
using namespace tcnyc::profile;
int main(){
    assert(active.load()==0);
    {
        Scope parent(0x1000);
        assert(active.load()==0x1000);
        {
            StageScope s(scene);
            Scope child(0x2000);
            sample(active.load(),stage.load(),2,1000);
            auto saved=suspend();
            assert(active.load()==0&&stage.load()==guest);
            {Scope other(0x3000);sample(active.load(),stage.load(),1,2000);}
            resume(saved);
            assert(active.load()==0x2000&&stage.load()==scene);
            sample(active.load(),stage.load(),2,10000);
        }
        assert(active.load()==0x1000&&stage.load()==guest);
        sample(active.load(),stage.load(),2,1500);
    }
    assert(active.load()==0);
    sample(0,guest,2,1000);
    assert(ticks[2].load()==4&&observed_us[2].load()==8500&&idle_us[2].load()==1000);
    assert(stage_us[2][scene].load()==6000&&stage_us[2][guest].load()==1500);
    report(stdout,2,60);
    return 0;
}
