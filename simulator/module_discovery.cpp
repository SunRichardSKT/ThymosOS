// SPDX-License-Identifier: AGPL-3.0-only
// Host experiment only. No GPIO, bus writes, persistence or actuator commands.
#include "../src/module_peer.h"
#include <cassert>
#include <cstdio>
using namespace Modules;

namespace Discovery {
// Only test on a dedicated, idle smart port with EN low and FAULT_N released.
// Keep the discovery link separate from the link that can issue commands.
struct Survey {
    Link rx;
    unsigned hits=0;
    uint8_t actual=0,flags=0;
    template<typename Exchange>
    void scan(uint32_t now,bool faultHigh,Exchange send){
        hits=actual=flags=0;
        if(!faultHigh)return;
        for(uint8_t type=Eyes;type<=Heat;type++,now+=200){
            auto request=rx.make(now,type,Query);
            uint8_t wire[Frame::Size],reply[Frame::Size];
            request.encode(wire);
            // Deterministic host transport. A real driver schedules timeouts in tick().
            int latency=send(wire,reply);
            if(latency<0)continue;
            for(uint8_t c:reply)if(rx.accept(now+latency,type,c)){
                hits++;actual=rx.last.kind;flags=rx.last.flags;
            }
        }
        if(hits!=1)actual=0;
    }
    bool matches(uint8_t expected)const{
        return actual && actual==expected && (flags&Ready) && !(flags&(Fault|Output));
    }
};

// Optional 16-byte pressure-board label. Serial is assigned at assembly.
using Tag=uint8_t[16];
void label(Tag& t,uint32_t serial){
    memset(t,0,sizeof t);
    memcpy(t,"G2ID",4);t[4]=1;t[5]=0x10;t[6]=2;t[7]=4;
    for(int i=0;i<4;i++)t[8+i]=uint8_t(serial>>(8*i));
    t[15]=Frame::crc(t);
}
uint32_t pressureId(const Tag& t){
    if(memcmp(t,"G2ID",4)||t[4]!=1||t[5]!=0x10||t[6]!=2||t[7]!=4||
       t[12]||t[13]||t[14]||t[15]!=Frame::crc(t))return 0;
    uint32_t id=0;
    for(int i=0;i<4;i++)id|=uint32_t(t[8+i])<<(8*i);
    return id==UINT32_MAX?0:id;
}
enum Evidence { Absent, Candidate, Labelled, Conflict };
// A hub channel may only be attributed an address absent from the upstream bus.
Evidence pressure(bool adc,bool tagPresent,bool overlap,const Tag& data){
    if(overlap)return Conflict;
    if(!tagPresent)return adc?Candidate:Absent;
    return adc&&pressureId(data)?Labelled:Conflict;
}
}

int main(){
    using namespace Discovery;
    Survey s;
    for(uint8_t kind=Eyes;kind<=Heat;kind++){
        Peer peer(kind);peer.ready=true;
        int delay=40,calls=0;
        bool corrupt=false,stale=false;
        auto exchange=[&](const uint8_t* tx,uint8_t* reply){
            calls++;
            assert(tx[4]==Query&&!peer.enable&&!peer.active);
            Frame f;
            for(int j=0;j<Frame::Size;j++)if(peer.accept(tx[j],100,f)){
                assert(!peer.active && !peer.duty && !peer.pwm[0]);
                if(stale)--f.seq;
                f.encode(reply);if(corrupt)reply[7]^=1;
                return delay;
            }
            return -1;
        };
        s.scan(0,false,exchange);assert(!calls&&!s.actual);
        s.scan(0,true,exchange);
        assert(s.actual==kind && s.matches(kind) && !s.matches(kind==Heat?Eyes:Heat));
        if(kind!=Eyes)assert(!(s.flags&Calibrated)); // identity does not imply calibration
        delay=200;s.scan(0,true,exchange);assert(!s.actual);
        delay=40;corrupt=true;s.scan(0,true,exchange);assert(!s.actual);
        corrupt=false;stale=true;s.scan(0,true,exchange);assert(!s.actual);
        stale=false;peer.tripped=true;s.scan(0,true,exchange);
        assert(s.actual==kind&&!s.matches(kind));
    }
    auto many=[](const uint8_t* tx,uint8_t* reply){
        Frame f;f.kind=tx[3];f.seq=tx[5];f.op=Status;f.flags=Ready;f.encode(reply);return 40;
    };
    s.scan(0,true,many);assert(s.hits==3&&!s.actual);
    Tag a,b;
    label(a,101);label(b,102);
    assert(pressureId(a)==101 && pressureId(b)==102);
    assert(pressure(true,false,false,a)==Candidate);
    assert(pressure(true,true,false,a)==Labelled);
    assert(pressure(true,true,true,a)==Conflict);
    assert(pressure(false,true,false,a)==Conflict);
    assert(pressure(false,false,false,a)==Absent);
    printf("Pressure label 101:");
    for(auto v:a)printf(" %02X",v);
    puts("");
    a[8]^=1;assert(pressure(true,true,false,a)==Conflict);
    label(b,0);assert(!pressureId(b));
    puts("PASS: typed queries, wrong port, faults, CRC, sequence, timeout, ambiguous replies, pressure tags and upstream alias");
}
