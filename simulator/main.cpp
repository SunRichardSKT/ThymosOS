// SPDX-License-Identifier: AGPL-3.0-only
// Host test of the same recognition and output state machines as RevE.
#include "pipeline.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace Thymos;
int main(){
    Profile p;p.defaults();p.parts[0].channel=2;p.parts[2].channel=0;
    Recognition recognizer;Body physical;Dispatcher motor;
    assert(physical.devices.add(2,1));
    Sample s;s.epoch=1;
    Trigger trigger;
    auto tick=[&](uint64_t t,bool down,bool valid=true){
        s.now=t;++s.sequence;
        s.physical[2]={t,t,unsigned(t/100+1),valid,!down,down};
        auto& v=s.physical[2];
        physical.scan(p,[&](int){return Observation{t,v.since,v.id,valid,!down,down};},false,t);
        s.generation=physical.seq;
        if(motor.running())motor.cancel(motor.check(physical,t));
        return recognizer.step(p,s,trigger);
    };
    for(int t:{10,20,30})assert(!tick(t,false));
    assert(tick(100,true) && trigger.rule==0);
    Event e;e.id=1;e.epoch=trigger.epoch;e.at=trigger.at;e.rule=p.rules[trigger.rule];e.generation=trigger.generation;
    assert(motor.submit(e,physical,101,1000,true)==Result::Accepted);
    motor.status=Result::Started;
    assert(!recognizer.step(p,s,trigger)); // duplicate sample
    tick(120,false);assert(motor.status==Result::Ended);
    e.id=2;assert(motor.submit(e,physical,121,1000,true)==Result::Ended);
    assert(motor.submit(e,physical,1100,1000,true)==Result::Expired);
    ++s.epoch;physical.reset();assert(physical.devices.add(2,1));
    assert(!tick(1500,true));
    for(int t:{1600,1610,1620})tick(t,false);
    assert(tick(1700,true));
    e.id=3;e.at=trigger.at;e.generation=trigger.generation;
    assert(motor.submit(e,physical,1701,1000,true)==Result::Accepted);
    tick(1702,false,false);assert(motor.status==Result::Ended);
    puts("SIMULATED PASS: press -> local output -> release, late AI, reboot, sensor loss");
}
