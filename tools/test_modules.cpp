// SPDX-License-Identifier: AGPL-3.0-only
#include "module_ports.h"
#include "module_peer.h"
#include <cassert>
#include <cstdio>
using namespace Modules;
struct Bus {
    static uint8_t registers[256],buf[16];
    static bool put(uint8_t r,const uint8_t* v,size_t n){
        if(n==16)memcpy(buf,v,n);
        else registers[r]=*v;
        return true;
    }
    static bool get(uint8_t r,uint8_t* v,size_t n){
        if(n==16)memcpy(v,buf,n);
        else *v=registers[r];
        return true;
    }
};
uint8_t Bus::registers[256]={};
uint8_t Bus::buf[16]={};
bool reply(Link& p,Frame f,int kind,uint32_t now){
    uint8_t data[16];
    f.encode(data);
    bool ok=false;
    for(auto v:data)ok|=p.accept(now,kind,v);
    return ok;
}
void serial(){
    Link p;
    int16_t servo[]={-800,800,12,0};
    assert(!p.start(0,Motion,servo,1000));
    auto f=p.make(20,Motion,Query);f.op=Status;f.flags=Ready;
    assert(!reply(p,f,Eyes,30));
    ++f.seq;assert(!reply(p,f,Motion,40));--f.seq;
    uint8_t bytes[16];f.encode(bytes);bytes[13]^=1;
    for(auto b:bytes)assert(!p.accept(50,Motion,b));
    assert(reply(p,f,Motion,70));
    assert(!p.start(100,Motion,servo,1000)); // uncalibrated
    f=p.make(300,Motion,Query);f.op=Status;f.flags=Ready|Calibrated;
    assert(!reply(p,f,Motion,500)); // stale
    f=p.make(0xfffffff0,Motion,Query);f.op=Status;f.flags=Ready|Calibrated;
    assert(reply(p,f,Motion,20));
    assert(p.start(40,Motion,servo,1500));
    assert(!p.expired(80,Motion)&&p.expired(620,Motion));
    p.stop();assert(!p.running);
    servo[1]=1001;assert(!p.start(100,Motion,servo,1500));
    f=p.make(500,Heat,Query);f.op=Status;f.flags=Ready|Calibrated;
    f.value[0]=230;f.value[1]=240;f.value[2]=300;
    assert(reply(p,f,Heat,550));
    int16_t set[]={301,0,0,0};
    assert(!p.start(560,Heat,set,100));
    set[0]=280;assert(p.start(560,Heat,set,100)&&p.expired(660,Heat));
    p.last.value[1]=310;assert(p.expired(580,Heat));
    p.last.value[1]=260;p.last.flags|=Fault;assert(p.expired(580,Heat));
    p.stop();p.last.kind=Eyes;p.last.flags=Ready;
    int16_t eyes[]={2,-80,80,101};
    assert(!p.start(600,Eyes,eyes,1000));
    eyes[3]=30;assert(p.start(600,Eyes,eyes,1000));
}
void uart(){
    Bridge<Bus> b;
    assert(b.open()&&Bus::registers[10*8]==5&&Bus::registers[11*8]==0);
    assert(Bus::registers[0]==12&&Bus::registers[2]==12);
    assert(Bus::registers[3*8]==3&&Bus::registers[3*8+2]==3);
    Bus::registers[8*8]=64;
    Link p;Frame f=p.make(100,Eyes,Query);
    assert(b.send(0,f));assert(Bus::buf[3]==Eyes);
    Bus::registers[5*8]=1;Bus::registers[9*8]=16;
    f.op=Status;f.flags=Ready;f.encode(Bus::buf);
    assert(b.poll(0,p,120)&&p.usable(120,Eyes));
    assert(b.set(1)&&Bus::registers[11*8]==1);
    Bus::registers[5*8]=0x10;
    assert(b.poll(0,p,130)&&!p.usable(130,Eyes)&&b.errors[0]==1);
    b.close();assert(Bus::registers[11*8]==0);
}
void exchange(Link& l,Peer& peer,uint32_t now,uint8_t op){
    Frame f=l.make(now,peer.kind,op),ack;
    uint8_t data[16];f.encode(data);
    int frames=0;
    for(auto b:data)if(peer.accept(b,now+20,ack))frames++;
    assert(frames==1&&reply(l,ack,peer.kind,now+40));
}
void peers(){
    Link l;
    Peer motion(Motion);motion.ready=true;
    exchange(l,motion,0,Query);assert(!l.usable(40,Motion));
    for(auto& t:motion.travel){t.low=900;t.center=1500;t.high=2000;}
    exchange(l,motion,100,Query);
    int16_t pose[]={-1000,0,1000,500};assert(l.start(150,Motion,pose,1500));
    motion.enable=true;exchange(l,motion,200,Set);
    assert(motion.active&&motion.pwm[0]==900&&motion.pwm[3]==1750);
    motion.tick(820);assert(!motion.active&&motion.tripped&&!motion.pwm[1]);
    exchange(l,motion,900,Set);assert(!motion.active&&!l.usable(941,Motion));
    motion.enable=false;assert(motion.clearFault(false));
    Peer eye(Eyes);eye.ready=true;eye.enable=true;
    exchange(l,eye,1200,Query);
    int16_t gaze[]={3,60,-20,10};
    assert(l.start(1250,Eyes,gaze,1000));exchange(l,eye,1300,Set);
    assert(eye.active&&eye.target[2]==-20);exchange(l,eye,1400,Stop);assert(!eye.active);
    Peer heater(Heat);heater.ready=true;
    exchange(l,heater,1500,Query);assert(!l.usable(1540,Heat));
    // Synthetic test values only, not product limits.
    Thermal& h=heater.heat;
    h.limit=300;h.trip=320;h.cooldown=250;h.hysteresis=5;h.dutyLimit=100;
    h.fresh=true;h.measured=220;h.guard=223;heater.enable=true;
    exchange(l,heater,1600,Query);
    int16_t temp[]={275,0,0,0};
    assert(l.start(1650,Heat,temp,500));exchange(l,heater,1700,Set);
    assert(heater.duty==100);
    h.measured=275;heater.tick(1750);assert(!heater.duty);
    h.measured=260;h.guard=321;heater.tick(1760);
    assert(!heater.active&&heater.tripped&&!heater.duty);
    heater.enable=false;assert(!heater.clearFault(false));
    h.measured=220;h.guard=223;assert(heater.clearFault(false));
    heater.enable=true;exchange(l,heater,1800,Set);assert(heater.duty==100);
    h.fresh=false;heater.tick(1830);assert(!heater.duty&&heater.tripped);
}
int main(){
    serial();uart();peers();
    Proximity r;r.read(380);assert(r.near);r.read(420);assert(r.near);
    r.read(500);assert(!r.near);r.read(100);r.read(-1);assert(!r.near);
    Badge b;b.learn(0);b.raw[0]=2000;b.learn(1);
    b.raw[0]=1850;b.classify();assert(b.match==1);
    b.raw[0]=1000;b.classify();assert(b.match==-1);
    b.raw[0]=-30000;b.classify();assert(b.match==-1);
    Lights l;l.paint(2,0,0,true,0);
    for(auto v:l.color)assert(!v);
    l.paint(0,100,0,true,1);assert(l.color[0]==255&&l.color[11]==40);
    const uint8_t data[]={255,216,1,2,255,217};
    assert(jpeg(data,sizeof data)&&!jpeg(data,5)&&!jpeg(data,0));
    puts("PASS module framing, UART/FIFO, lease, interlocks, timing, badge, proximity, RGB and JPEG checks");
}
