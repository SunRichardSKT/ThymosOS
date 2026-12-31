// SPDX-License-Identifier: AGPL-3.0-only
// Exercise the device half of the host protocol without a motor or an RTOS.
#include <atomic>
#include <cassert>
#include <cstdio>
#include <string>
#include "os_body.h"
#include "os_kernel.h"
#include "os_codec.h"

using String=std::string;
namespace Rtos {std::atomic<bool> inhibit{false},paused{false};}
namespace Thymos {
struct {template<class F> void call(F f){f();}} qCmd;
struct {bool supports(int){return true;}} kernel;
struct {bool available(uint64_t){return !Rtos::inhibit;}} heart;
Profile config;
Body body;
Inbox inbox;
std::atomic<uint32_t> epoch{1};
Dispatcher motor;
uint64_t now=1000;
unsigned starts=0;
bool maintenance(){return Rtos::paused;}
bool approved(){return !Rtos::inhibit;}
uint64_t touchNow(){return now;}
String partName(int i){return std::to_string(i);}
String idOf(const Event& e){return "sim-"+std::to_string(e.id);}
Result requestBeat(const Event& e,uint16_t ttl){
    auto r=motor.submit(e,body,now,ttl,approved());
    if(r!=Result::Accepted)return r;
    ++starts;
    return motor.status=Result::Started;
}
}
#include "host_tools.h"
using namespace Thymos;

int main(){
    config.defaults();config.mode=Interaction;config.ttl=400;
    body.active=1;body.generation[0]=1;
    auto& v=body.detector.inputs[0];v.down=true;v.sample=now;
    inbox.lease=15000;
    assert(inbox.push(now,config.rules[0],Physical,false));
    auto& event=inbox.jobs[0];event.generation=1;event.epoch=1;
    auto call=[](String name,int id=1,int ttl=500){
        JsonDocument in,out;
        in["id"]="sim-"+std::to_string(id);
        in["ttl_ms"]=ttl;
        hostTools.reply(name,in.as<JsonVariantConst>(),out);
        return out;
    };
    assert(call("body.get_state")["interaction_id"]=="sim-1");
    assert(call("haptic.play",2)["output"]=="rejected");
    assert(call("haptic.play",1,0)["output"]=="rejected");
    assert(call("haptic.play")["output"]=="started");
    assert(call("haptic.play")["replayed"]==true);
    assert(call("haptic.result")["output"]=="started");
    assert(starts==1 && event.responded && !event.rule.beat);
    assert(call("body.get_state")["interaction_id"].isNull());
    hostTools.reset();
    assert(call("haptic.result")["output"]=="unknown");
    motor.cancel();
    event.id=2;event.responded=false;event.rule.beat=true;
    body.active=0;v.down=false;
    assert(call("haptic.play",2)["output"]=="interaction_ended");
    body.active=1;v.down=true;
    event.id=3;event.rule.beat=true;now+=401;
    assert(call("haptic.play",3,3000)["output"]=="expired");
    now+=100;
    assert(call("body.get_state")["valid"]==false);
    event.id=4;event.rule.beat=true;event.at=now;
    v.sample=now;Rtos::inhibit=true;
    assert(call("body.get_state")["valid"]==false);
    assert(call("haptic.play",4)["output"]=="disabled");
    assert(starts==1);
    puts("SIMULATED PASS: live contact, authorization, TTL, release, receipts, inhibition");
}
