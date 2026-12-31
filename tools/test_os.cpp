// SPDX-License-Identifier: AGPL-3.0-only
#include <cassert>
#include <cstdio>
#include <string>
#include "os_codec.h"
#include "os_body.h"
#include "os_kernel.h"
#include "heartbeat_bench.h"
// Exercise the exact firmware heartbeat policy against a deterministic port.
namespace Gen2 {
constexpr int BootButton=0;
bool active=false,powerLost=false;
unsigned starts=0;
const char* result="idle";
bool inspecting(){return false;}
bool powerFault(){return powerLost;}
uint32_t busResets(){return 0;}
bool heartBusy(){return active;}
const char* heartState(){return result;}
void stopHeart(){active=false;result="cancelled";}
bool checkHeart(){return !active && !powerLost;}
void tickHeartbeatBench(bool){}
void serviceHeart(){}
bool pulse(bool){active=true;++starts;result="playing";return true;}
}
namespace Thymos {
static Dispatcher scheduler;
static Profile config;
static Profile& physicalProfile=config;
static Mood motorMood;
static Body body;
static uint64_t clockMs=0;
static bool boot=false,otaActive=false,otaCommitted=false,storageError=false;
static struct {bool engaged=false;} calibration;
static struct {
    unsigned char lock=0;
    unsigned char getUChar(const char*,int){return lock;}
    bool putUChar(const char*,unsigned char v){lock=v;return true;}
} prefs;
constexpr int LOW=0;
int digitalRead(int){return !boot;}
uint64_t touchNow(){return clockMs;}
int constrain(int value,int low,int high){return value<low?low:value>high?high:value;}
}
#include "os_heart.h"
using namespace Thymos;
static void heartbeatPolicy(){
    config.defaults();config.mode=Interaction;
    heart.begin();heart.tick(clockMs=1800);
    assert(heart.checked && heart.available(clockMs));
    assert(body.devices.add(0,0));
    auto scan=[](uint64_t at,bool down){
        clockMs=at;
        body.scan(config,[=](int){return Observation{at,at,1,true,!down,down};},false,at);
        heart.guard(at);
    };
    scan(1810,false);scan(1820,false);scan(1830,false);scan(1850,true);
    Event ev;ev.rule=config.rules[0];ev.id=1;ev.at=1850;ev.generation=body.seq;
    assert(heart.request(ev,3000)==Result::Started && Gen2::active);
    scan(1920,false);
    assert(!Gen2::active && scheduler.status==Result::Ended);
    heart.tick(clockMs=3000);
    ev.id=2;
    assert(heart.request(ev,3000)==Result::Ended && Gen2::starts==1);
    ev.source=Head;ev.rule=config.virtuals[0];
    assert(heart.request(ev,100)==Result::Expired);
    ev.at=3000;assert(heart.request(ev,3000)==Result::Started);
    boot=true;heart.tick(clockMs=3060);
    assert(!Gen2::active && prefs.lock && !strcmp(heart.fault,"local_stop"));
    boot=false;assert(heart.retry());
    Gen2::powerLost=true;heart.tick(clockMs=3070);assert(!heart.retry());
    Gen2::powerLost=false;assert(heart.retry());
    config.mode=Continuous;heart.tick(clockMs=5000);
    assert(Gen2::active && Gen2::starts==3);
    otaActive=true;heart.tick(clockMs=5010);assert(!Gen2::active);
    otaActive=false;
}
static void arm(Sensor& v,uint64_t base=100){
    for(int i=0;i<3;i++) v.read(base+10*i,true,true,false,0,0,false);
}
static void hold(Sensor& v,uint64_t t,int id=1){ v.read(t,true,false,true,id,t,false); }
static void release(Sensor& v,uint64_t t){ v.read(t,true,true,false,0,0,false); }
static void actions(){
    Settings c;c.defaults();
    Detector d;Sensor& a=d.inputs[0];
    hold(a,100);assert(d.match(c,200,false,-1,false)==-1);
    release(a,201);arm(a,205);hold(a,330,2);
    assert(d.match(c,330,false,-1,false)==0);
    assert(d.match(c,5000,false,-1,false)==-1);
    a.read(5001,false,false,false,0,0,false);hold(a,5010,3);
    assert(d.match(c,5050,false,-1,false)==-1);
    release(a,5100);arm(a,5200);a.read(5300,true,false,true,4,5300,true);
    assert(d.match(c,5500,false,-1,false)==-1);
    a.read(5550,true,false,true,4,5300,true);
    a.read(5600,true,false,true,4,5300,false);
    assert(a.maskedStarts==1 && d.match(c,5600,false,-1,false)==-1);
    a.read(5650,false,false,false,4,5300,false);
    assert(a.maskedStarts==1);
    d.reset();arm(a);hold(a,270);
    assert(a.maskedStarts==0);
    c.rules[8]=c.rules[0];c.rules[8].hold=1500;c.count=9;
    assert(d.match(c,300,false,-1,false)==-1);
    assert(d.match(c,1770,false,-1,false)==8);
    assert(d.match(c,2000,false,-1,false)==-1);
    d.reset();arm(a);hold(a,260);release(a,400);
    assert(d.match(c,402,false,-1,false)==0);
    c.count=2;c.rules[0].mask=0;c.rules[0].pose=Upright;
    c.rules[1].pose=Upright;c.rules[1].hold=2000;
    for(int mode=0;mode<3;mode++){
        d.reset();auto& hand=d.inputs[1];
        assert(d.match(c,150,true,0,false)==-1);
        if(mode) {arm(hand,200);hold(hand,300);}
        if(mode==1)release(hand,510);
        assert(d.match(c,1900,true,0,false)==-1);
        assert(d.match(c,2000,true,-1,false)==-1);
        if(mode==2)release(hand,2350);
        assert(d.match(c,2800,true,90,false)==(mode==2?1:0));
        assert(d.match(c,3100,true,90,false)==-1);
        d.match(c,3200,false,-1,false);
        assert(d.match(c,3300,true,90,false)==-1);
    }
    d.reset();c.rules[1].pose=Any;c.rules[1].mask=3;
    arm(a);arm(d.inputs[1]);hold(a,400);hold(d.inputs[1],900);
    assert(d.match(c,2400,false,-1,false)==-1);
    assert(d.match(c,2900,false,-1,false)==1);
}
static void authority(){
    Settings s;s.defaults();Inbox q;q.lease=15001;
    assert(q.push(100,s.virtuals[2],Hug,true));
    uint32_t id=q.jobs[0].id;
    assert(!q.accepts(300,Model,id) && q.accepts(14000,External,id));
    q.lease=27000;assert(q.accepts(16000,External,id));
    assert(!q.accepts(27000,External,id));q.detach(true);q.lease=44000;
    assert(q.push(28000,s.rules[0],Physical,true));
    assert(!q.accepts(28001,External,id) && q.accepts(28001,Model,id));
    q.pop();assert(!q.accepts(28002,Model,id)&&!q.accepts(28002,External,id));
    assert(q.jobs[0].owner==External);q.detach(false);assert(q.jobs[0].owner==Local);
    q.pop();assert(!q.count);
    for(unsigned i=0;i<Inbox::Capacity;++i)assert(q.push(29000,s.rules[0],0,true));
    assert(!q.push(29000,s.rules[0],0,true) && q.dropped==1);
    assert(!q.accepts(149000,Model,q.jobs[0].id));
}
static void recovery(){
    Settings s;assert(s.duration(1)==3&&s.duration(12)==12&&s.duration(45)==30);
    Mood m;m.set(100,Calm,80,12);
    auto saved=m;assert(saved.resume(300,1000000+7*60000,1000000));
    assert(m.strength(100+7*60000)==saved.strength(300));
    assert(saved.remaining(300)==5*60000);
    saved.set(400,Keep,80,18);assert(saved.remaining(400)==5*60000-100);
    assert(!saved.resume(500,0,1000000)&&saved.strength(500)==0);
    assert(!m.resume(1,1000000+13*60000,1000000));
    Recent<Entry,MaxPhone> phone;Recent<Summary,MaxAI> ai;
    for(int i=1;i<=7;i++){
        Entry row;row.at=i*1000;row.source=i==7?Hug:Physical;
        phone.push(row,s.phoneMinutes,s.phoneCount);
        if(!row.source)ai.push(row,s.aiMinutes,s.aiCount);
    }
    assert(phone.count==7&&ai.count==5&&ai.items[0].at==6000);
    phone.trim(7001,1440,2);phone.trim(7100,1440,50);
    assert(phone.count==2&&ai.count==5);
    ai.trim(606000,10,5);assert(ai.count==0);
}
static void codec(){
    Settings s;s.defaults();strcpy(s.key,"fake-key");strcpy(s.client,"fake-token");
    JsonDocument d;settingsView(d.to<JsonObject>(),s);
    std::string output;serializeJson(d,output);
    assert(output.find("fake-")==std::string::npos);
    assert(!parseSettings(d.as<JsonVariantConst>(),s));
    d["url"]="https://sample.invalid/chat";d["api"]=true;d["model"]="m";
    assert(parseSettings(d.as<JsonVariantConst>(),s) && !*s.key);
    d["key"]="new";assert(!parseSettings(d.as<JsonVariantConst>(),s));
    d["rules"][1]["mask"]=1;assert(parseSettings(d.as<JsonVariantConst>(),s));
    assert(!endpoint("http://test/x")&&!endpoint("https://evil@test/x")&&!endpoint("https://test/x?key=x"));
    Decision result;d.clear();
    d["mood"]=3;d["level"]=54;d["minutes"]=1;d["beat"]=true;
    assert(result.parse(d.as<JsonVariantConst>()));
    d["level"]=101;assert(!result.parse(d.as<JsonVariantConst>()));
    d["level"]=70;d["motor"]=1;assert(!result.parse(d.as<JsonVariantConst>()));
}
struct IO {
    static uint8_t regs[256];
    static bool failStop;
    static bool read(uint8_t r,uint8_t& v){v=regs[r];return true;}
    static bool write(uint8_t r,uint8_t v){if(r==1 && v==0x40 && failStop)return false;regs[r]=v;return true;}
};
uint8_t IO::regs[256]={0xE0};bool IO::failStop=false;
static void motor(){
    Gen2::HeartbeatBench<IO> b;
    assert(b.probe()&&b.pair(200,true)&&IO::regs[4]==8);
    IO::regs[12]=0;b.tick(250,false,true);
    assert(!b.active()&&!strcmp(b.state(),"done"));
    assert(b.pair(1000,false)&&IO::regs[4]==7);
    IO::failStop=true;b.cancel();assert(!strcmp(b.state(),"stop_unconfirmed"));
    IO::regs[0]=0;assert(!b.probe()&&!strcmp(b.state(),"wrong_chip"));
}
static void lifecycle(){
    static int stops=0;
    Kernel k; // input-only until an output budget is provided
    Driver source{"sensor",Resource::PressureBanks,Pressure,0,[](){return true;},
        [](Frame& f){f.angle=70;},[](){stops=stops*10+1;}};
    Driver sink{"motor",Resource::HeartPort,Beat|CancelBeat,Pressure,[](){return true;},
        [](Frame& f){assert(f.angle==70);},[](){stops=stops*10+2;}};
    assert(k.install(sink)==Registration::Dependency);
    Driver costed=source;costed.power={1,2,21};
    Kernel measured(20);
    assert(measured.install(costed)==Registration::Budget && !measured.size());
    costed.power={1,2,15};assert(measured.install(costed)==Registration::Ready);
    Driver output=sink;output.power={1,2,6};
    assert(measured.install(output)==Registration::Budget && measured.reserve==15);
    assert(k.install(source)==Registration::Ready);
    assert(k.install(source)==Registration::Conflict);
    auto conflict=sink;conflict.resource=source.resource;
    assert(k.install(conflict)==Registration::Conflict && !k.supports(Beat));
    Driver broken=sink;broken.start=[](){return false;};
    assert(k.install(broken)==Registration::Failed && stops==2 && k.size()==1);
    assert(k.install(sink)==Registration::Ready && k.supports(Pressure|Beat));
    Frame f{100,false,0};k.tick(f);
    k.shutdown();assert(!k.size() && !k.supports(Beat) && stops==221);
}
static void bodyPipeline(){
    Profile p;p.defaults();
    Body b;
    assert(!b.devices.add(-1,0) && !b.devices.add(2,8));
    assert(b.devices.add(1,0));
    assert(!b.devices.add(2,0) && !b.devices.add(1,2));
    assert(b.devices.bound(1) && !b.devices.bound(2));
    p.parts[0].channel=1;assert(!p.validMap());
    p.parts[1].channel=0;assert(p.validMap());
    uint32_t id=0;
    auto sample=[&](uint64_t t,bool down,bool valid=true){
        if(down && !b.active)++id;
        b.scan(p,[&](int ch){
            assert(ch==1);
            return Observation{t,t,id,valid,!down,down};
        },false,t);
        return b.detector.match(p,t,false,-1,false,p.patterns);
    };
    auto armInput=[&](uint64_t t){sample(t,false);sample(t+10,false);sample(t+20,false);};
    p.patterns[0].count=3;
    armInput(100);assert(sample(180,true)<0);
    assert(sample(200,true)<0 && b.seq==1 && b.active==1);
    armInput(300);assert(sample(380,true)<0);
    armInput(400);assert(sample(480,true)==0 && b.latest().down && b.latest().slot==0);
    Event e;e.id=1;e.at=480;e.rule=p.rules[0];e.generation=b.seq;
    Dispatcher d;
    assert(d.submit(e,b,480,0,true)==Result::Expired);
    assert(d.submit(e,b,480,3000,false)==Result::Disabled);
    assert(d.submit(e,b,480,100,true)==Result::Accepted);
    assert(d.check(b,580)==Result::Expired);
    d.status=Result::Started;
    assert(d.check(b,580)==Result::Started);
    Event later=e;later.id=2;
    assert(d.submit(later,b,500,100,true)==Result::Busy);
    assert(d.submit(e,b,510,100,true)==Result::Started);
    sample(590,false);assert(!b.latest().down && d.check(b,590)==Result::Ended);
    d.cancel(Result::Ended);assert(!d.running());
    armInput(620);sample(680,true);
    assert(!b.live(e.rule.mask,e.generation,680));
    assert(d.submit(later,b,680,1000,true)==Result::Ended);
    later.generation=b.seq;
    assert(!b.live(1,b.seq,1181));
    assert(d.submit(later,b,680,1000,true)==Result::Accepted);
    sample(701,false,false);assert(d.check(b,701)==Result::Ended);
    for(int i=0;i<12;i++){armInput(1000+200*i);sample(1080+200*i,true);}
    assert(b.count==Body::Depth && b.overwritten && b.latest().down);
    assert(!b.live(1,later.generation,3300));
    b.reset();assert(!b.count && !b.active && !b.devices.bound(1));
    assert(b.devices.add(1,0));
    armInput(5100);sample(5200,true);armInput(5300);sample(5400,true);armInput(5500);
    assert(sample(11000,true)==-1);
    p.parts[0].channel=-1;sample(11010,true);assert(!b.active);
}
static void migration(){
    Settings old;old.defaults();strcpy(old.client,"legacy-secret");
    old.revision=97;old.rules[2].hold=1420;
    Profile p;static_cast<Settings&>(p)=old;
    assert(p.parts[2].channel==2 && p.rules[2].hold==1420 && p.revision==97 && !p.immediate);
    JsonDocument doc;profileView(doc.to<JsonObject>(),p);
    std::string view;serializeJson(doc,view);assert(view.find("legacy-secret")==std::string::npos);
    assert(!parseProfile(doc.as<JsonVariantConst>(),p));
    doc["parts"][0]["channel"]=1;assert(parseProfile(doc.as<JsonVariantConst>(),p));
    doc["parts"][1]["channel"]=0;
    doc["rules"][0]["count"]=3;doc["rules"][0]["window"]=6500;
    assert(!parseProfile(doc.as<JsonVariantConst>(),p) && p.patterns[0].count==3);
    doc["rules"][0]["hold"]=200;assert(parseProfile(doc.as<JsonVariantConst>(),p));
    doc["rules"][0]["hold"]=0;doc["ttl"]=3001;assert(parseProfile(doc.as<JsonVariantConst>(),p));
    doc["ttl"]=3000;doc["parts"][2]["channel"]=-2;assert(parseProfile(doc.as<JsonVariantConst>(),p));
}
int main(){
    lifecycle();bodyPipeline();migration();heartbeatPolicy();
    actions();authority();recovery();codec();motor();
    printf("PASS: Thymos registry, mapping, edge ring, repeat window, contact cancellation, deadline, migration, sensor/pose/hold, lease handover, stale/duplicate replies, bounded history, mood decay, settings, key redaction and motor guard\n");
}
