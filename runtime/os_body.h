// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "os_engine.h"

namespace Thymos {
// Compiled RevE adapters claim individual ADS inputs, not the whole shared
// I2C bus. Power switching and the mux remain owned by gen2_board.
struct PressureDevice {
    int8_t channel=-1, line=-1;
    bool ready() const {return channel>=0;}
};
struct Registry {
    PressureDevice pads[Channels];
    uint16_t conflicts=0;
    bool add(int channel,int line){
        if(channel<0 || channel>=Channels || line<0 || line>=8)return false;
        for(const auto& d:pads)if(d.ready() && (d.channel==channel || d.line==line)){
            conflicts|=1U<<channel;
            return false;
        }
        pads[channel]={int8_t(channel),int8_t(line)};
        return true;
    }
    bool bound(int channel) const {
        return channel>=0 && channel<Channels && pads[channel].ready();
    }
};
struct Observation {
    uint64_t at=0,since=0;
    uint32_t id=0;
    bool valid=false,released=false,active=false;
};
struct Edge {
    uint32_t sequence=0;
    uint64_t at=0;
    uint8_t slot=0;
    bool down=false;
};
// A single reader consumes the current level for rules. Slower observers
// only need the last few transitions. Cancellation never waits on a reader.
struct Body {
    static constexpr unsigned Depth=16;
    Detector detector;
    Registry devices;
    Edge recent[Depth];
    uint32_t seq=0, generation[Channels]={}, overwritten=0;
    unsigned count=0;
    uint16_t active=0;
    void reset(){
        detector.reset();devices=Registry{};active=0;count=0;
        memset(generation,0,sizeof(generation));
    }
    const Edge& latest(unsigned n=0) const {return recent[(seq-1-n)%Depth];}
    template<class Reader> void scan(const Profile& p,Reader read,bool noise,uint64_t now){
        active=0;
        for(int i=0;i<Channels;i++){
            const int ch=p.parts[i].channel;
            const Observation x=devices.bound(ch)?read(ch):Observation{};
            Sensor& v=detector.inputs[i];
            const bool before=v.down;
            const auto previous=v.touch;
            v.read(x.at,x.valid,x.released,x.active,x.id,x.since,noise);
            if(v.down)active|=1U<<i;
            if(before==v.down && !(v.down && previous!=v.touch))continue;
            const uint32_t serial=++seq;
            generation[i]=serial;
            recent[(serial-1)%Depth]={serial,x.valid?x.at:now,uint8_t(i),v.down};
            if(count<Depth)++count;
            else ++overwritten;
        }
    }
    bool live(uint16_t mask,uint32_t ticket,uint64_t now) const {
        if((active&mask)!=mask)return false;
        for(int i=0;i<Channels;i++)if(mask&(1U<<i)){
            const auto& v=detector.inputs[i];
            if(!v.down || now<v.sample || now-v.sample>500 || int32_t(generation[i]-ticket)>0)return false;
        }
        return true;
    }
};
enum class Result:uint8_t {None, Accepted, Started, Done, Ended, Expired, Busy, Disabled, Stopped, Failed};
inline const char* describe(Result r){
    static const char* const labels[]={"none","accepted","started","done","interaction_ended",
        "expired","busy","disabled","stopped","failed"};
    return labels[unsigned(r)];
}
// Grant exactly one finite pair. A persistent rhythm and manual BOOT tests
// are separate modes. No request is deferred to the next free motor slot.
struct Dispatcher {
    uint32_t id=0, generation=0;
    uint16_t mask=0;
    uint64_t deadline=0;
    Result status=Result::None;
    bool running() const {return status==Result::Accepted || status==Result::Started;}
    Result check(const Body& body,uint64_t now) const {
        if(!body.live(mask,generation,now))return Result::Ended;
        if(status==Result::Accepted && now>=deadline)return Result::Expired;
        return status;
    }
    Result submit(const Event& event,const Body& body,uint64_t now,uint32_t ttl,bool permitted){
        if(event.responded || (id && event.id==id))return status;
        if(!permitted || !event.rule.beat)return Result::Disabled;
        if(!ttl || ttl>3000 || now<event.at || now-event.at>=ttl)return Result::Expired;
        if(!body.live(event.rule.mask,event.generation,now))return Result::Ended;
        if(running())return Result::Busy;
        id=event.id;mask=event.rule.mask;generation=event.generation;deadline=event.at+ttl;
        return status=Result::Accepted;
    }
    void cancel(Result why=Result::Stopped){if(running())status=why;}
};
}
