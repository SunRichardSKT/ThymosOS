// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "os_model.h"
#include "os_reve.h"

namespace Thymos {
static_assert(MAX_CHANNELS==Channels,"Update action masks with channel count");
static bool wasPaused=false;
static uint32_t historyRevision=0;
static uint64_t lastTick=0;

static bool apiReady(uint64_t now){
    return config.api && WiFi.status()==WL_CONNECTED && systemWallTime() && now>=retryAt;
}
static String idOf(const Event& e){return touchBoot+"-"+String(e.id);}
static void detach(uint64_t now){
    session="";
    inbox.detach(apiReady(now));
}
static void expire(uint64_t now){
    if(inbox.lease && !inbox.connected(now)) detach(now);
    while(inbox.count && now-inbox.jobs[0].at>=120000){inbox.pop();++inbox.dropped;}
}
// Device owner only. New epochs invalidate old body snapshots and AI requests.
static void invalidateInputs(){
    heart.cancelInteraction();body.reset();registerPads();inspectionUntil=touchNow()+300;
    physicalProfile.revision=++epoch;
    xQueueOverwrite(qProfile,&physicalProfile);
}
static void restartInputs(){
    inbox.count=0;
    qCmd.call([]{
        physicalProfile=config;
        // Only local rules and wiring cross into the real-time domain.
        memset(physicalProfile.key,0,sizeof(physicalProfile.key));
        memset(physicalProfile.client,0,sizeof(physicalProfile.client));
        memset(physicalProfile.character,0,sizeof(physicalProfile.character));
        invalidateInputs();
    });
}
static void resetFor(const String& name){
    if(name=="set_gen2_pose_reference" || name=="set_gen2_pressure_banks" ||
       name=="set_channel_state" || name=="set_channel_config" || name=="set_input_enabled" ||
       name=="set_operating_mode" || name=="set_sensor_config" || name=="apply_pressure_calibration" ||
       name=="set_gen2_inspection" || name=="capture_pressure_calibration") invalidateInputs();
}
static void moodView(JsonObject out,uint64_t now){
    uint8_t strength=mood.strength(now);
    out["mood"]=strength?mood.kind:0;
    out["level"]=strength;out["seconds"]=strength?(mood.remaining(now)+999)/1000:0;
}
static void details(JsonObject out,const Summary& row,uint64_t now){
    out["label"]=row.label;out["mask"]=row.mask;out["pose"]=row.pose;
    out["age"]=(stamp(now)-row.at)/1000;
}
static void context(JsonObject out,uint64_t now){
    trim(now);
    const Event& e=inbox.jobs[0];
    out["v"]=1;out["uptime_ms"]=now;out["event_ms"]=e.at;
    out["id"]=idOf(e);out["name"]=config.name;out["character"]=config.character;
    moodView(out["state"].to<JsonObject>(),now);
    out["minMinutes"]=config.low;out["maxMinutes"]=config.high;
    auto action=out["current"].to<JsonObject>();
    writeRule(action,e.rule);
    action["source"]=e.source?"virtual":"physical";
    action["observation"]=e.source?"virtual":e.rule.mask?(e.rule.pose?"contact_pose":"contact"):"pose";
    action["count"]=e.taps;
    bool live=false,available=false;
    qCmd.call([&]{
        live=e.epoch==epoch.load() && body.live(e.rule.mask,e.generation,touchNow());
        available=heart.available(touchNow());
        auto parts=action["parts"].to<JsonArray>();
        for(int i=0;i<Channels;i++)if(e.rule.mask&(1<<i))parts.add(partName(i));
    });
    action["phase"]=e.source||!e.rule.mask?"instant":live?"active":"ended";
    action["ttl_ms"]=config.ttl;
    action["beat"]=e.rule.beat && !e.responded && live && now-e.at<config.ttl && available;
    auto recent=out["recent"].to<JsonArray>();
    if(book&&!restorePending) for(unsigned i=0;i<book->ai.count;i++)
        details(recent.add<JsonObject>(),book->ai.items[i],now);
}
static Result complete(uint64_t now,const Decision& decision,uint16_t ttl=0){
    const Event& e=inbox.jobs[0];
    Entry item;
    item.at=stamp(e.at);item.source=e.source;item.owner=e.owner;
    strcpy(item.label,e.rule.label);item.mask=e.rule.mask;item.pose=e.rule.pose;
    item.mood=decision.mood;
    if(decision.mood!=Keep){
        item.level=decision.level;item.minutes=config.duration(decision.minutes);
        mood.set(now,item.mood,item.level,item.minutes);
    }
    Result outcome=Result::None;
    qCmd.call([&]{
        motorMood=mood;
        if(e.responded)outcome=scheduler.id==e.id?scheduler.status:Result::Started;
    });
    if(!e.responded && decision.beat)outcome=requestBeat(e,ttl?ttl:config.ttl);
    item.beat=e.responded || outcome==Result::Started;
    if(book){
        book->phone.push(item,config.phoneMinutes,config.phoneCount);
        if(!e.source) book->ai.push(item,config.aiMinutes,config.aiCount);
        ++historyRevision;
        if(!flushAt) flushAt=now+2500;
    }
    inbox.pop();
    return outcome;
}
static bool enqueue(uint64_t now,const Rule& r,uint8_t source,const Trigger* trigger=nullptr){
    restore(now,true);expire(now);
    if(!inbox.push(now,r,source,apiReady(now)))return false;
    Event& e=inbox.jobs[inbox.count-1];
    e.generation=trigger?trigger->generation:0;
    e.epoch=trigger?trigger->epoch:epoch.load();
    if(trigger)e.at=trigger->at;
    // Opt-in local feedback never pre-decides a mood or authorizes a second pair.
    if(config.immediate && !source && r.mask && r.beat){
        e.responded=requestBeat(e,config.ttl)==Result::Started;
        if(!e.responded)e.rule.beat=false;
    }
    return true;
}
static void acceptTrigger(const Trigger& t,uint64_t now){
    if(t.epoch!=epoch.load() || t.rule<0 || t.rule>=config.count || now<t.at || now-t.at>=3000){
        ++eventDrops;return;
    }
    if(enqueue(now,config.rules[t.rule],Physical,&t))inbox.jobs[inbox.count-1].taps=config.patterns[t.rule].count;
}
static void pollModel(uint64_t now,bool paused){
    Exchange* x=nullptr;
    if(!exchanging || xQueueReceive(finished,&x,0)!=pdTRUE) return;
    exchanging=false;
    // A stop changes the profile revision without cancelling the mood decision.
    // Other configuration edits invalidate the whole inbox.
    if(x->revision==config.revision || (x->id && inbox.accepts(now,Model,x->id))){
        apiState=x->ok?"ok":x->status==200?"invalid":x->status?"http_error":"network_error";
        retryAt=x->ok?0:now+30000;
        if(!paused && inbox.accepts(now,Model,x->id) && inbox.jobs[0].epoch==epoch.load()){
            if(x->ok) complete(now,x->decision);
            else inbox.jobs[0].owner=Local;
        }
    }
    delete x;
}
static void process(uint64_t now){
    if(!inbox.count) return;
    Event& e=inbox.jobs[0];
    if(e.epoch!=epoch.load()){inbox.pop();return;}
    if(e.owner==External) return;
    if(e.owner==Model){
        if(exchanging || remotePending) return;
        if(apiReady(now)){
            JsonDocument doc;
            context(doc.to<JsonObject>(),now);
            String payload=encode(doc);
            if(!doc.overflowed() && payload.length()==measureJson(doc) && dispatch(config,e.id,payload)) return;
            retryAt=now+30000;
        }
        e.owner=Local;
    }
    Decision d;
    d.mood=e.rule.mood;d.level=e.rule.level;d.minutes=e.rule.minutes;d.beat=e.rule.beat;
    complete(now,d);
}
static void deviceTask(void*){
    static Sample sample;
    uint32_t previous=0;
    uint64_t sent=0;
    bool outputsBlocked=false;
    for(;;){
        const uint64_t now=touchNow();
        Rtos::watchDevice();
        const uint32_t stop=Rtos::takeStops();
        const bool inhibited=Rtos::inhibit.load();
        if(stop || (inhibited && !outputsBlocked))heart.pause();
        if(inhibited && !outputsBlocked){
            // A previous motor fault must not mask a system-wide shutdown.
            outputsBlocked=true;
            heart.lock("power_fault");
            Modules::shutdown();
        }
        if(lastTick && now-lastTick>longestLoop.load())longestLoop=now-lastTick;
        lastTick=now;
        if(!otaActive&&!otaCommitted)touchTick();
        bool paused=maintenance();
        if(paused!=wasPaused){invalidateInputs();wasPaused=paused;}
        Rtos::paused.store(paused);
        Frame frame{touchNow(),paused,uint8_t(motorMood.strength(now)?motorMood.kind:0)};
        kernel.tick(frame);
        bool changed=previous!=body.seq;
        if(!paused && frame.now>=inspectionUntil && (changed || frame.now-sent>=10)){
            sample.now=sent=frame.now;sample.angle=frame.angle;sample.reference=frame.reference;
            sample.noise=frame.blanking;sample.epoch=epoch.load();sample.generation=previous=body.seq;
            ++sample.sequence;
            for(int i=0;i<Channels;i++){
                auto v=body.devices.bound(i)?pressureSample(i,frame.now):Observation{};
                sample.physical[i]={v.at,v.since,v.id,v.valid,v.released,v.active};
            }
            if(changed && !xQueueSend(qEdge,&sample,0)){
                ++edgeDrops;invalidateInputs(); // cancel first, rearm from released samples
            }else{
                xQueueOverwrite(latestSample,&sample);Rtos::notify(Rtos::Body);
            }
        }
        // Commands run after stop, resampling and cancellation, never in an ISR.
        qCmd.service(pdMS_TO_TICKS(CONFIG_THYMOS_DEVICE_MS));
    }
}
static void behaviorTask(void*){
    for(;;){
        const uint64_t now=touchNow();
        const bool paused=Rtos::paused.load();
        while(inbox.count && inbox.jobs[0].epoch!=epoch.load())inbox.pop();
        expire(now);pollModel(now,paused);
        if(!paused){
            bool restoring=restorePending;
            restore(now);
            if(restoring&&!restorePending)qCmd.call([]{motorMood=mood;});
            Trigger trigger;
            if(xQueueReceive(qRule,&trigger,0))acceptTrigger(trigger,touchNow());
            process(touchNow());
            if(flushAt && now>=flushAt && !exchanging)flush(touchNow());
        }
        Rtos::qWeb.service(pdMS_TO_TICKS(5));
    }
}
}
