// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "os_store.h"
#include "os_kernel.h"
#include "os_heart.h"
#include "gen2_modules.h"

namespace Thymos {
static bool enabled(int i){
    const ChannelConfig& c=channels[i];
    return sensorEnabled && physicalChannel(c) && c.kind==DeviceKind::PRESSURE && c.mux>=0 && c.mux<8;
}
static bool fresh(int i,uint64_t now){
    const auto& v=readings[i];
    return enabled(i) && !Gen2::powerFault() && v.valid && v.source=="sensor" && now-v.at<=500;
}

static void registerPads(){
    body.devices=Registry{};
    for(int i=0;i<Channels;i++)if(enabled(i))body.devices.add(i,channels[i].mux);
}
static Observation pressureSample(int i,uint64_t now){
    const auto& v=readings[i];const auto& t=touches[i];
    return {v.at,t.started,t.id,fresh(i,now) && !(t.active&&t.simulated),
            v.raw<=channels[i].off,t.active};
}
static Kernel kernel(CONFIG_THYMOS_PEAK_MA);
static uint64_t inspectionUntil=0;
static void installRevE(){
    // Only register adapters here. Registration never arms a port, drives a
    // motor or infers a sensor's existence from an I2C acknowledgement.
    const Driver drivers[]={
        {"ads1115",Resource::PressureBanks,Pressure|ContactEdges,0,
         [](){registerPads();return true;},
         [](Frame& f){
             if(f.paused || f.now<inspectionUntil)return;
             f.blanking=f.now<heart.quietUntil || Gen2::heartBusy();
             body.scan(physicalProfile,[&f](int i){return pressureSample(i,f.now);},f.blanking,f.now);
             heart.guard(f.now);
         }, [](){body.reset();}},
        {"bmi270",Resource::InternalImu,Orientation,0,
         [](){return true;},[](Frame& f){if(!f.paused)f.reference=Gen2::osPose(f.angle);},[](){}},
#if CONFIG_THYMOS_HEART_GUARD_VERIFIED && CONFIG_THYMOS_HEART_MA > 0
        {"drv2605l",Resource::HeartPort,Beat|CancelBeat,ContactEdges,
         [](){heart.begin();return true;},[](Frame& f){heart.tick(f.now);},[](){heart.pause();},
         {CONFIG_THYMOS_HEART_IDLE_MA,CONFIG_THYMOS_HEART_TYPICAL_MA,CONFIG_THYMOS_HEART_MA}},
#endif
        {"extensions",Resource::Expansion,Accessories,0,
         [](){return true;},[](Frame& f){Modules::tick(f.paused,f.mood);},[](){Modules::shutdown();}}
    };
    for(const auto& driver:drivers){
        if(kernel.install(driver)==Registration::Ready)continue;
        if(driver.resource==Resource::HeartPort){heart.fault="budget";continue;}
        kernel.shutdown();
        heart.lock("registration");
        break;
    }
}
static Result requestBeat(const Event& e,uint16_t ttl){
    Result answer=Result::Busy;
    qCmd.call([&]{
        if(!kernel.supports(Beat|CancelBeat) || e.epoch!=epoch.load())answer=Result::Disabled;
        else answer=heart.request(e,ttl);
    },true);
    return answer;
}
static String partName(int i){
    const auto& part=physicalProfile.parts[i];
    if(*part.name)return String(part.name);
    if(channels[i].configured && channels[i].name.length())return channels[i].name;
    return String("部位 ")+String(i+1);
}
static void bodyView(JsonObject o,uint64_t now){
    o["uptime_ms"]=now;o["active"]=body.active;o["sequence"]=body.seq;
    o["overwritten"]=body.overwritten;o["conflicts"]=body.devices.conflicts;
    o["output"]=describe(scheduler.status);
    o["heartbeat"]=kernel.supports(Beat|CancelBeat) && heart.available(now);
    auto drivers=o["drivers"].to<JsonArray>();
    for(unsigned i=0;i<kernel.size();i++)drivers.add(kernel[i].id);
    auto list=o["events"].to<JsonArray>();
    for(unsigned i=0;i<body.count && i<4;i++){
        const auto& e=body.latest(i);auto entry=list.add<JsonObject>();
        entry["id"]=e.sequence;entry["slot"]=e.slot;entry["at"]=e.at;
        entry["event"]=e.down?"body.touch.started":"body.touch.ended";
    }
}
}
