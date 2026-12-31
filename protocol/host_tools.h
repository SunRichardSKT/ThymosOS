// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace Thymos {
// Called by the behavior owner only after checking the external AI session.
// A command consumes at most the heartbeat permission of the pending action.
// Mood inference continues. A replay reads the original acknowledgement.
struct HostTools {
    struct Ack {String id;Result output=Result::None;};
    Ack recent[Inbox::Capacity];
    unsigned next=0;
    void reset(){for(auto& r:recent)r.id="";next=0;}
    void reply(const String& op,JsonVariantConst in,JsonDocument& out){
        Event* event=inbox.count && inbox.jobs[0].owner==External ? &inbox.jobs[0] : nullptr;
        if(op=="body.get_capabilities"){
            out["contact"]=kernel.supports(ContactEdges);
            out["haptic"]=config.mode==Interaction && kernel.supports(Beat|CancelBeat) && approved();
            return;
        }
        if(op=="body.get_state"){
            qCmd.call([&]{
                const uint64_t now=touchNow();
                out["uptime_ms"]=now;
                auto list=out["contacts"].to<JsonArray>();
                if(maintenance() || Rtos::inhibit.load()){out["valid"]=false;return;}
                unsigned count=0;
                for(int i=0;i<Channels;i++){
                    const auto& v=body.detector.inputs[i];
                    if(!v.sample || now<v.sample || now-v.sample>500)continue;
                    ++count;
                    if(v.down){
                        auto contact=list.add<JsonObject>();
                        contact["part"]=partName(i);contact["age_ms"]=now-v.sample;
                    }
                }
                out["valid"]=count!=0;
                if(event && event->epoch==epoch.load() && event->rule.mask && event->rule.beat &&
                   !event->responded && now>=event->at && now-event->at<config.ttl &&
                   body.live(event->rule.mask,event->generation,now) && heart.available(now)){
                    out["interaction_id"]=idOf(*event);
                    out["remaining_ms"]=config.ttl-(now-event->at);
                }
            });
            return;
        }
        const String id=in["id"]|"";
        out["id"]=id;
        for(const auto& r:recent)if(id.length() && r.id==id){
            out["output"]=describe(r.output);out["replayed"]=true;return;
        }
        if(op=="haptic.result"){out["output"]="unknown";return;}
        uint16_t ttl=0;
        if(!event || !event->rule.mask || !event->rule.beat || event->source!=Physical || event->responded ||
           idOf(*event)!=id || event->epoch!=epoch.load() || Rtos::paused.load() ||
           !number(in["ttl_ms"],ttl,1,3000)){
            out["output"]="rejected";return;
        }
        Ack& receipt=recent[next++%Inbox::Capacity];
        receipt.id=id;
        receipt.output=requestBeat(*event,ttl<config.ttl?ttl:config.ttl);
        event->responded=receipt.output==Result::Started;
        // Even a busy/rejected command must never be retried by a late model.
        event->rule.beat=false;
        out["output"]=describe(receipt.output);
    }
};
static HostTools hostTools;
}
