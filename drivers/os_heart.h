// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace Thymos {
static bool approved(){
#ifdef THYMOS_IDF
    return Rtos::ready.load() && Rtos::powerOK.load() && !Rtos::inhibit.load();
#else
    return true;
#endif
}
static bool maintenance(){return otaActive||otaCommitted||calibration.engaged||Gen2::inspecting();}
struct Heart {
    const char* fault=nullptr;
    bool checked=false,released=false,automatic=false;
    uint64_t next=0,quietUntil=0;
    uint32_t resets=0;
    void begin(){
        resets=Gen2::busResets();
        int lock=prefs.getUChar("os_stop",0);
        if(lock) fault=lock==2?"stop_unconfirmed":"locked";
    }
    void lock(const char* why){
        if(fault && !strcmp(fault,"stop_unconfirmed")) return;
        if(!fault || strcmp(why,"stop_unconfirmed")==0){
            fault=why;
            if(!prefs.putUChar("os_stop",!strcmp(why,"stop_unconfirmed")?2:1)) storageError=true;
        }
        checked=automatic=false;
        scheduler.cancel();
    }
    void pause(){
        Gen2::stopHeart();
        checked=automatic=false;
        scheduler.cancel();
        if(!strcmp(Gen2::heartState(),"stop_unconfirmed")) lock("stop_unconfirmed");
    }
    bool retry(){
        if(!approved() || maintenance() || Gen2::powerFault() || Gen2::heartBusy() || !Gen2::checkHeart()) return false;
        if(!prefs.putUChar("os_stop",0)) return false;
        fault=nullptr;checked=true;resets=Gen2::busResets();return true;
    }
    bool available(uint64_t now) const {
        return approved() && physicalProfile.mode==Interaction && checked && !fault && !maintenance() &&
               !Gen2::heartBusy() && !Gen2::powerFault() && now>=next &&
               digitalRead(Gen2::BootButton)!=LOW && Gen2::busResets()==resets;
    }
    void cancelInteraction(Result why=Result::Stopped){
        if(!scheduler.running())return;
        scheduler.cancel(why);
        pause();
    }
    void guard(uint64_t now){
        if(!scheduler.running())return;
        auto checkedState=scheduler.check(body,now);
        if(checkedState==Result::Ended || checkedState==Result::Expired)cancelInteraction(checkedState);
    }
    Result request(const Event& e,uint16_t ttl){
        uint64_t now=touchNow();
        auto r=scheduler.submit(e,body,now,ttl,available(now));
        if(r!=Result::Accepted)return r;
        guard(touchNow());
        if(!scheduler.running())return scheduler.status;
        if(!available(touchNow()))return scheduler.status=Result::Disabled;
        return play(now)?scheduler.status=Result::Started:scheduler.status=Result::Failed;
    }
    int bpm(uint64_t now) const {
        int intensity=motorMood.strength(now);
        int delta=(motorMood.kind==Calm?-8:motorMood.kind==Excited?18:10)*intensity/100;
        return constrain(int(physicalProfile.bpm)+delta,55,90);
    }
    const char* state() const {
        if(fault) return fault;
        if(maintenance()) return "paused";
        if(!approved())return "unverified";
        if(Gen2::heartBusy()) return automatic?"playing":"bench";
        if(!physicalProfile.mode) return "off";
        if(!checked) return "checking";
        return physicalProfile.mode==Continuous?"running":"ready";
    }
    void tick(uint64_t now){
        bool down=digitalRead(Gen2::BootButton)==LOW;
        if(!down) released=true;
        if(Gen2::powerFault() || resets!=Gen2::busResets()){
            resets=Gen2::busResets();
            bool engaged=physicalProfile.mode || Gen2::heartBusy();
            pause();
            if(engaged) lock(Gen2::powerFault()?"power_fault":"bus_reset");
            return;
        }
        if(maintenance() || !approved()){if(checked || Gen2::heartBusy())pause();return;}
        if(fault) return;
        if(!physicalProfile.mode){
            Gen2::tickHeartbeatBench(true);
            if(Gen2::heartBusy()) quietUntil=now+250;
            if(!strcmp(Gen2::heartState(),"stop_unconfirmed")) lock("stop_unconfirmed");
            return;
        }
        if(down){
            if(released){pause();lock("local_stop");}
            return;
        }
        if(now<1500) return;
        if(!checked){
            if(!Gen2::checkHeart()){
                const char* reason=Gen2::heartState();
                lock(!strcmp(reason,"idle")?"i2c":reason);
                return;
            }
            checked=true;
        }
        Gen2::serviceHeart();
        if(Gen2::heartBusy()){quietUntil=now+160;return;}
        if(automatic){
            automatic=false;
            if(strcmp(Gen2::heartState(),"done")){scheduler.cancel(Result::Failed);lock(Gen2::heartState());return;}
            scheduler.cancel(Result::Done);
        }
        if(now>=next && physicalProfile.mode==Continuous)play(now);
    }
    bool play(uint64_t now){
        if(!approved())return false;
        if(!Gen2::pulse(motorMood.kind==Calm || motorMood.strength(now)<55)){lock(Gen2::heartState());return false;}
        automatic=true;quietUntil=now+160;next=now+60000/bpm(now);
        return true;
    }
};
static Heart heart;
}
