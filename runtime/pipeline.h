// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "os_body.h"
namespace Thymos {
// Physical samples are already debounced. The consumer owns matching,
// combination windows and the history of distinct presses.
struct Level {uint64_t at,since;uint32_t id;bool valid,released,active;};
struct Sample {
    uint64_t now=0;
    uint32_t epoch=0,generation=0,sequence=0;
    int angle=-1;
    bool reference=false,noise=false;
    Level physical[Channels]{};
};
struct Trigger {
    uint64_t at=0;
    uint32_t epoch=0,generation=0,sequence=0;
    int rule=-1;
};
struct Recognition {
    Detector detector;
    uint32_t sequence=0,epoch=0;
    bool step(const Profile& p,const Sample& s,Trigger& out){
        if(epoch!=s.epoch){detector.reset();epoch=s.epoch;sequence=0;}
        if(s.sequence<=sequence)return false;
        sequence=s.sequence;
        for(int slot=0;slot<Channels;slot++){
            const int ch=p.parts[slot].channel;
            const Level v=ch>=0 && ch<Channels?s.physical[ch]:Level{};
            detector.inputs[slot].read(v.at,v.valid,v.released,v.active,v.id,v.since,s.noise);
        }
        int index=detector.match(p,s.now,s.reference,s.angle,s.noise,p.patterns);
        if(index<0)return false;
        out={s.now,s.epoch,s.generation,sequence,index};
        return true;
    }
};
}
