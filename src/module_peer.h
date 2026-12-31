// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "module_logic.h"

// Portable end of the link for the Pico / STM32 application loop. The caller
// supplies measured limits, EN and sample validity, and applies outputs AFTER tick.
namespace Modules {
struct Travel {
    uint16_t low=0,center=0,high=0;
    bool valid()const{return low && low<center && center<high;}
    uint16_t pulse(int n)const{
        if(!valid()||n<-1000||n>1000)return 0;
        return center+int32_t(n)*(n<0?center-low:high-center)/1000;
    }
};
struct Thermal {
    int16_t limit=0,trip=0,cooldown=0,hysteresis=0;
    uint16_t dutyLimit=0; // per thousand, never inferred from the NTC reading
    int16_t measured=0,guard=0;
    bool fresh=false;
    bool valid()const{
        return 0<cooldown && cooldown<limit && limit<trip && hysteresis>0 &&
               hysteresis<limit && dutyLimit && dutyLimit<=1000;
    }
    bool safe()const{
        return valid()&&fresh&&measured>=0&&guard>=0&&measured<trip&&guard<trip;
    }
};
struct Peer {
    const uint8_t kind;
    explicit Peer(uint8_t type):kind(type){}
    Travel travel[4];
    Thermal heat;
    Decoder decoder;
    bool ready=false,enable=false,tripped=false,active=false;
    uint16_t pwm[4]={},duty=0;
    int16_t target[4]={};
    uint32_t last=0;
    bool calibrated()const{
        if(kind==Heat)return heat.valid();
        if(kind==Motion){
            for(const auto& t:travel)if(!t.valid())return false;
            return true;
        }
        return kind==Eyes;
    }
    void stop(){
        active=false;duty=0;
        memset(target,0,sizeof target);memset(pwm,0,sizeof pwm);
    }
    void tick(uint32_t now,bool hardwareFault=false){
        if(hardwareFault || (kind==Heat&&ready&&heat.valid()&&!heat.safe()) ||
           (active&&now-last>=600))tripped=true;
        if(!enable||!ready||!calibrated()||tripped){stop();return;}
        if(!active)return;
        if(kind==Heat){
            if(!heat.safe()||target[0]>heat.limit){tripped=true;stop();return;}
            if(heat.measured>=target[0])duty=0;
            else if(heat.measured<=target[0]-heat.hysteresis)duty=heat.dutyLimit;
        }
        if(kind==Motion)for(int i=0;i<4;i++)pwm[i]=travel[i].pulse(target[i]);
    }
    // Local reset only, with host EN withdrawn. No UART command clears a trip.
    bool clearFault(bool hardwareFault){
        if(enable||hardwareFault||!ready||!calibrated())return false;
        if(kind==Heat&&(!heat.safe()||heat.measured>heat.cooldown||heat.guard>heat.cooldown))return false;
        stop();tripped=false;return true;
    }
    bool accept(uint8_t byte,uint32_t now,Frame& ack){
        Frame f;
        if(!decoder.feed(byte,f)||f.kind!=kind||f.flags)return false;
        tick(now);
        if(f.op==Stop)stop();
        else if(f.op==Set){
            bool ok=ready&&enable&&!tripped&&calibrated();
            if(kind==Heat)ok=ok&&heat.safe()&&f.value[0]>0&&f.value[0]<=heat.limit;
            if(kind==Motion)for(int i=0;i<4;i++)ok=ok&&travel[i].pulse(f.value[i]);
            if(kind==Eyes)ok=ok&&f.value[0]>=0&&f.value[0]<=7&&abs(int(f.value[1]))<=100&&
                             abs(int(f.value[2]))<=100&&f.value[3]>=0&&f.value[3]<=100;
            if(ok){
                memcpy(target,f.value,sizeof target);last=now;active=true;tick(now);
            }else stop();
        }else if(f.op!=Query)return false;
        ack=Frame();ack.kind=kind;ack.op=Status;ack.seq=f.seq;
        ack.flags=(ready?Ready:0)|(calibrated()?Calibrated:0)|(tripped?Fault:0)|(active?Output:0);
        if(kind==Heat){
            ack.value[0]=heat.fresh?heat.measured:INT16_MIN;
            ack.value[1]=heat.fresh?heat.guard:INT16_MIN;
            ack.value[2]=heat.limit;ack.value[3]=duty;
        }else memcpy(ack.value,target,sizeof target);
        return true;
    }
};
}
