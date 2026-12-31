// SPDX-License-Identifier: AGPL-3.0-only
#ifdef GEN2_REVE
#include <Arduino.h>
#include <Wire.h>
#include <VL53L1X.h>
#include <bme68x.h>
#include "gen2_board.h"
#include "gen2_modules.h"
#include "module_media.h"
#include "tasks.h"
#include "module_ports.h"

namespace Modules {
namespace {
bool put(uint8_t addr,uint8_t reg,const uint8_t* data,size_t n){
    Wire.beginTransmission(addr);
    bool ok=Wire.write(reg)==1 && Wire.write(data,n)==n;
    return Wire.endTransmission()==0 && ok;
}
bool reg(uint8_t addr,uint8_t index,uint8_t value){return put(addr,index,&value,1);}
bool get(uint8_t addr,uint8_t index,uint8_t* data,size_t n){
    Wire.beginTransmission(addr);Wire.write(index);
    if(Wire.endTransmission(false)!=0 || Wire.requestFrom(addr,n,true)!=n)return false;
    return Wire.readBytes(data,n)==n;
}
struct Sc16 {
    static bool put(uint8_t r,uint8_t* data,size_t n){return Modules::put(0x4d,r,data,n);}
    static bool get(uint8_t r,uint8_t* data,size_t n){return Modules::get(0x4d,r,data,n);}
};
Media media;
Rtos::Mailbox qAudio;
void mediaTask(void*){
    for(;;){
        qAudio.service(pdMS_TO_TICKS(2));
        if(Rtos::inhibit.load() || Rtos::paused.load()){
            if(media.busy() || media.data())media.reset();
        }else media.tick(millis());
    }
}
void startMedia(){
    if(Rtos::tasks[Rtos::Audio])return;
    qAudio.create(Rtos::Audio,3);
    Rtos::launch(Rtos::Audio,mediaTask);
}
void clearMedia(){qAudio.call([]{media.reset();});}
Bridge<Sc16> bridge;
Link ports[3];
bool direct=false,follow=false;
uint8_t pins=0,lastMood=0;
uint32_t pollAt=0,resets=0;
const char* issue=nullptr;

VL53L1X laser;
Proximity proximity;
Badge badge;
Lights strip;
enum Device { Lamp, Range, Magnet, Nose, BranchCount };
struct NoseDriver {
    bme68x_dev dev{};
    bme68x_data data{};
    uint8_t address=0x76;
    bool pending=false,valid=false;
    uint32_t started=0;
    float baseline=0;
    bool begin(){
        dev.intf=BME68X_I2C_INTF;dev.intf_ptr=&address;dev.amb_temp=25;
        dev.delay_us=[](uint32_t t,void*){delayMicroseconds(t);};
        dev.read=[](uint8_t r,uint8_t* b,uint32_t n,void* ctx)->int8_t{
            return get(*(uint8_t*)ctx,r,b,n)?0:-1;
        };
        dev.write=[](uint8_t r,const uint8_t* b,uint32_t n,void* ctx)->int8_t{
            return put(*(uint8_t*)ctx,r,b,n)?0:-1;
        };
        uint8_t id=0;
        for(uint8_t a:{0x76,0x77}){
            if(!get(a,0xd0,&id,1)||id!=0x61)continue;
            address=a;
            if(bme68x_init(&dev)!=BME68X_OK||dev.variant_id!=BME68X_VARIANT_GAS_HIGH)continue;
            bme68x_conf c={};
            c.os_hum=BME68X_OS_2X;c.os_temp=BME68X_OS_2X;c.os_pres=BME68X_OS_1X;
            c.odr=BME68X_ODR_NONE;
            bme68x_heatr_conf h={};
            h.enable=BME68X_ENABLE;h.heatr_temp=300;h.heatr_dur=100;
            return !bme68x_set_conf(&c,&dev) && !bme68x_set_heatr_conf(BME68X_FORCED_MODE,&h,&dev);
        }
        return false;
    }
    bool poll(uint32_t now){
        if(!pending){
            started=now;pending=true;
            return !bme68x_set_op_mode(BME68X_FORCED_MODE,&dev);
        }
        if(now-started<200)return true;
        uint8_t fields=0;
        if(bme68x_get_data(BME68X_FORCED_MODE,&data,&fields,&dev)!=BME68X_OK||!fields)return false;
        const int quality=BME68X_GASM_VALID_MSK|BME68X_HEAT_STAB_MSK;
        valid=(data.status&quality)==quality&&isfinite(data.gas_resistance)&&data.gas_resistance>0;
        pending=false;return true;
    }
} nose;
struct Branch {
    int channel=-1;
    uint32_t last=0,valid=0;
    bool ready=false,sampled=false;
};
Branch branches[BranchCount];
int brightness=15;
bool breathing=false;
bool running=false;
bool available(int k){return k==2?direct:bridge.opened;}
bool permit(int k){return k==2?digitalRead(7)==HIGH:bool(pins&(2U<<(k*2)));}
bool setGates(){
    digitalWrite(6,direct&&ports[2].running?HIGH:LOW);
    return !bridge.opened||bridge.set((ports[0].running?1:0)|(ports[1].running?4:0));
}
void sendDirect(const Frame& f){
    uint8_t data[Frame::Size];f.encode(data);Serial1.write(data,sizeof data);
}
void stop(int k){
    auto& p=ports[k];
    if(k==0)follow=false;
    p.stop();
    if(!available(k))return;
    Frame f=p.make(millis(),k+1,Stop);
    if(k==2){digitalWrite(6,LOW);sendDirect(f);}
    else bridge.send(k,f);
}
void closeLinks(){
    digitalWrite(6,LOW);
    bridge.close();
    if(direct){Serial1.end();direct=false;}
    pins=0;follow=false;
    for(auto& p:ports)p=Link();
}
bool service(uint32_t now){
    if(now-pollAt<10)return true;
    pollAt=now;
    if(bridge.opened&&!bridge.pins(pins))return false;
    for(int k=0;k<3;k++){
        if(!available(k))continue;
        auto& p=ports[k];
        if(!permit(k)){
            if(p.running)stop(k);
            p.seen=false;p.waiting=false;p.decoder=Decoder();
            if(k<2 && !bridge.poll(k,p,now))return false;
            continue;
        }
        if(k==2){
            for(int n=0;n<32 && Serial1.available();n++)p.accept(now,Heat,Serial1.read());
        }else if(!bridge.poll(k,p,now))return false;
        if(p.expired(now,k+1)){
            if(!p.usable(now,k+1))issue="lost";
            stop(k);continue;
        }
        if(!p.first && now-p.sent<(p.running?200U:400U))continue;
        if(!k&&follow&&p.running){
            p.command.value[0]=branches[Range].ready&&!proximity.near?7:lastMood;
        }
        Frame f=p.make(now,k+1,p.running?Set:Query);
        if(k==2)sendDirect(f);
        else if(!bridge.send(k,f))return false;
    }
    return setGates();
}
bool light(){
    int level=branches[Range].ready&&!proximity.near?0:brightness;
    strip.paint(lastMood,level,millis(),breathing,branches[Magnet].ready?badge.match:-1);
    return put(0x14,0x0b,strip.color,sizeof strip.color);
}
bool beginChip(int k){
    uint8_t b[3];
    if(k==Nose)return nose.begin();
    if(k==Lamp){
        // LP5012 ADDR1=ADDR0=0. Bind only the branch selected by the user.
        if(!reg(0x14,0,0)||!reg(0x14,1,0x3c)||!get(0x14,1,b,1)||b[0]!=0x3c)return false;
        strip=Lights();
        if(!put(0x14,0x0b,strip.color,12)||!reg(0x14,0,0x40))return false;
        return light();
    }
    if(k==Range){
        laser.setTimeout(60);
        if(!laser.init()||!laser.setDistanceMode(VL53L1X::Short)||!laser.setMeasurementTimingBudget(50000))return false;
        laser.startContinuous(100);return laser.last_status==0;
    }
    return get(0x35,0x0d,b,3)&&(b[0]&3)==1&&b[1]==0x49&&b[2]==0x54&&
           reg(0x35,2,0x70)&&reg(0x35,1,2);
}
bool readChip(int k,uint32_t now){
    Branch& b=branches[k];
    if(k==Nose)return nose.poll(now);
    if(k==Lamp)return light();
    if(k==Range){
        if(!laser.dataReady())return !laser.last_status&&now-b.valid<500;
        int mm=laser.read(false);
        if(laser.last_status)return false;
        proximity.read(laser.ranging_data.range_status==VL53L1X::RangeValid?mm:-1);
        b.valid=now;return true;
    }
    uint8_t v[7];
    if(!get(0x35,0x12,v,sizeof v)|| (v[6]&2))return false;
    if(!(v[6]&1))return now-b.valid<500;
    for(int i=0;i<3;i++)badge.raw[i]=int16_t((uint16_t(v[2*i])<<8)|v[2*i+1]);
    b.valid=now;b.sampled=true;badge.classify();return true;
}
bool detach(int k){
    Branch& b=branches[k];
    bool ok=true;
    if(b.channel>=0){
        ok=Gen2::selectPeripheral(b.channel);
        if(ok){
            if(k==Lamp)ok=reg(0x14,0,0);
            else if(k==Range){laser.stopContinuous();ok=!laser.last_status;}
            else if(k==Nose)ok=!bme68x_set_op_mode(BME68X_SLEEP_MODE,&nose.dev);
            else ok=reg(0x35,1,0);
            ok=Gen2::releasePeripheral()&&ok;
        }
    }
    b=Branch();
    if(k==Range)proximity.read(-1);
    if(k==Magnet)badge=Badge();
    if(k==Nose)nose=NoseDriver();
    return ok;
}
bool bind(int k,int ch){
    for(int i=0;i<BranchCount;i++)if(i!=k&&branches[i].channel==ch)return false;
    if(!detach(k)||!Gen2::selectPeripheral(ch))return false;
    bool ok=beginChip(k);
    if(!ok && k==Lamp)reg(0x14,0,0);
    if(!Gen2::releasePeripheral()){
        issue="stop_unconfirmed";
        return false;
    }
    if(!ok)return false;
    Branch& b=branches[k];b.channel=ch;b.ready=true;b.valid=b.last=millis();
    return true;
}
void pollBranch(uint32_t now){
    for(int i=0;i<BranchCount;i++){
        Branch& b=branches[i];
        if(!b.ready || now-b.last<100)continue;
        if(i==Nose&&!nose.pending&&b.sampled&&now-nose.started<10000)continue;
        if(i==Nose)b.sampled=true;
        b.last=now;
        bool ok=Gen2::selectPeripheral(b.channel);
        if(ok){ok=readChip(i,now);ok=Gen2::releasePeripheral()&&ok;}
        if(!ok){
            issue="branch";
            if(!detach(i))issue="stop_unconfirmed";
        }
        return; // Leave time for the pressure boards between transactions.
    }
}
int integer(JsonVariantConst v,int lo,int hi){
    if(!v.is<int>())return INT_MIN;
    int n=v.as<int>();return n>=lo&&n<=hi?n:INT_MIN;
}
}
void shutdown(){
    if(!running)return;
    running=false;
    for(int i=0;i<3;i++)if(ports[i].running)stop(i);
    closeLinks();clearMedia();
    for(int i=0;i<BranchCount;i++)if(!detach(i))issue="stop_unconfirmed";
}
void tick(bool paused,uint8_t mood){
    lastMood=mood;
    if(!running)return;
    if(paused || Gen2::powerFault() || Gen2::busResets()!=resets){
        issue=paused?"paused":Gen2::powerFault()?"power":"bus_reset";
        shutdown();return;
    }
    const uint32_t now=millis();
    if(!service(now)){issue="bridge";closeLinks();}
    if(!Gen2::heartBusy())pollBranch(now);
}
uint8_t* copyMedia(size_t& size,const char*& type){
    uint8_t* copy=nullptr;
    qAudio.call([&]{
        size=media.size();type=media.mime();
        if(media.data() && size){
            copy=static_cast<uint8_t*>(heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
            if(copy)memcpy(copy,media.data(),size);
        }
    });
    return copy;
}
void status(JsonObject o){
    uint32_t now=millis();
    o["bridge"]=bridge.opened;o["direct"]=direct;o["powerFault"]=Gen2::powerFault();
    o["issue"]=issue?issue:"";qAudio.call([&]{o["media"]=media.state();o["peak"]=media.peak;});
    o["follow"]=follow;
#ifdef GEN2_HEAT_LIMIT_DC
    o["heatLimit"]=GEN2_HEAT_LIMIT_DC;
#else
    o["heatLimit"]=0;
#endif
    auto links=o["ports"].to<JsonArray>();
    auto chips=o["chips"].to<JsonArray>();
    for(int i=0;i<3;i++){
        auto& p=ports[i];
        auto x=links.add<JsonObject>();
        bool online=available(i)&&permit(i)&&p.online(now);
        x["online"]=online;x["ready"]=online&&p.usable(now,i+1);
        x["active"]=p.running;
        if(online){
            x["flags"]=p.last.flags;
            auto values=x["values"].to<JsonArray>();
            for(auto v:p.last.value)values.add(v);
        }
        if(i<2)x["errors"]=bridge.errors[i];
    }
    for(auto& b:branches)chips.add(b.channel);
    if(nose.valid){
        auto n=o["nose"].to<JsonObject>();
        n["c"]=nose.data.temperature;n["rh"]=nose.data.humidity;
        n["pa"]=nose.data.pressure;n["ohm"]=nose.data.gas_resistance;
        if(nose.baseline>0)n["change"]=100*(nose.data.gas_resistance/nose.baseline-1);
    }
    o["distance"]=proximity.mm;o["near"]=proximity.near;o["badge"]=badge.match;
    o["learned"]=badge.saved;o["brightness"]=brightness;o["breathe"]=breathing;
    o["threshold"]=proximity.limit;
    if(branches[Magnet].sampled){
        auto xyz=o["xyz"].to<JsonArray>();for(auto v:badge.raw)xyz.add(v);
    }
}
const char* command(JsonVariantConst v,bool paused){
    const char* op=v["op"]|"";
    if(!strcmp(op,"off")){issue=nullptr;shutdown();return nullptr;}
    const int k=integer(v["index"],0,BranchCount-1);
    if(!strcmp(op,"stop")&&k>=0&&k<3){
        stop(k);if(!setGates()){closeLinks();issue="stop_unconfirmed";}return nullptr;
    }
    if(!strcmp(op,"clear")){clearMedia();return nullptr;}
    if(!strcmp(op,"unbind")&&k>=0)return detach(k)?nullptr:"模块关闭未确认，请检查接线";
    if(paused || Gen2::powerFault())return "维护中或供电异常，暂不可启用扩展";
    if(!running){running=true;resets=Gen2::busResets();}
    issue=nullptr;
    if(!strcmp(op,"links")){
        if(ports[0].running||ports[1].running||ports[2].running)return "请先停止动作";
        closeLinks();
        if(v["direct"]==true){
            Serial1.begin(9600,SERIAL_8N1,18,17);
            direct=true;
        }
        if(v["bridge"]==true&&!bridge.open())return "J9 双串口初始化失败，请核对地址 0x4D";
        return nullptr;
    }
    if(!strcmp(op,"snap")||!strcmp(op,"record")||!strcmp(op,"play")){
        startMedia();
        const char* reason=nullptr;
        qAudio.call([&]{
            if(Rtos::paused.load() || Rtos::inhibit.load())reason="维护或保护中";
            else if(media.busy())reason="正在采集或播放";
            else if(!strcmp(op,"snap"))media.snap();
            else if(!media.listen(!strcmp(op,"play")))reason="缺少录音或音频初始化失败";
        });
        return reason;
    }
    if(!strcmp(op,"bind")&&k>=0){
        int ch=integer(v["channel"],0,7);
        if(ch<0)return "请选择分支";
        if(k==Lamp){
            int level=integer(v["level"],0,100);
            if(level<0)return "亮度范围为 0 至 100";
            brightness=level;breathing=v["breathe"]==true;
        }else if(k==Range){
            int limit=integer(v["limit"],100,1200);
            if(limit<0)return "请检查靠近距离";
            proximity.limit=limit;
        }
        if(!bind(k,ch))return "分支被占用、无应答或初始化失败";
        return nullptr;
    }
    if(!strcmp(op,"baseline")){
        if(!nose.valid)return "请先获取有效的气体电阻读数";
        nose.baseline=nose.data.gas_resistance;return nullptr;
    }
    if(!strcmp(op,"learn")){
        int slot=integer(v["slot"],0,3);
        const Branch& m=branches[Magnet];
        if(slot<0||!m.sampled||millis()-m.valid>=400||(slot&&!(badge.saved&1)))
            return "请先读取磁场并记录空载背景";
        badge.learn(slot);badge.classify();return nullptr;
    }
    if(strcmp(op,"set")||k<0||k>=3)return "扩展指令无效";
    uint32_t now=millis();
    if(!available(k)||!permit(k)||!ports[k].usable(now,k+1))return "未收到可用模块及校准确认";
    int16_t values[4]={};
    auto a=v["values"].as<JsonArrayConst>();
    if(a.size()!=(k==2?1U:4U))return "动作参数数量不符";
    for(unsigned i=0;i<a.size();i++){
        int n=integer(a[i],-1000,1000);if(n==INT_MIN)return "动作参数无效";
        values[i]=n;
    }
    if(k==2){
#ifdef GEN2_HEAT_LIMIT_DC
        if(values[0]>GEN2_HEAT_LIMIT_DC)return "超出已验证的材料限值";
#else
        return "实物材料与独立保护未验收，当前仅开放双探头监测";
#endif
    }
    if(!ports[k].start(now,k+1,values,k==0?60000:k==1?1500:10000))return "请检查动作范围或模块状态";
    if(k==0)follow=v["follow"]==true;
    return nullptr;
}
}
#endif
