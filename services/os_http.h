// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "os_runtime.h"
#include "gateway_config.h"
#include "host_tools.h"
#include "gen2_modules.h"
#include "os_page_asset.h"
namespace Thymos {
static void state(JsonObject o,uint64_t now){
    trim(now);
    o["os"]="Thymos OS";o["v"]=1;
    o["runtime"]="esp-idf";o["gateway"]=gateway?gateway->address:"";o["gatewayOnline"]=gatewayOnline.load();
    auto diagnostics=o["tasks"].to<JsonArray>();
    for(int i=0;i<Rtos::Count;i++)if(Rtos::tasks[i]){
        auto item=diagnostics.add<JsonObject>();
        item["id"]=Rtos::spec[i].name;
        item["priority"]=uxTaskPriorityGet(Rtos::tasks[i]);
        item["freeStack"]=uxTaskGetStackHighWaterMark(Rtos::tasks[i]);
    }
    o["droppedEdges"]=edgeDrops.load();o["dispatched"]=dispatched.load();
    o["inhibit"]=Rtos::inhibit.load();o["powerGrant"]=Rtos::powerOK.load() && kernel.supports(Beat);
    Trigger last{};
    if(xQueuePeek(qMonitor,&last,0) && last.epoch==epoch.load())o["lastTrigger"]=last.sequence;
    o["flashBytes"]=ESP.getFlashChipSize();o["psramBytes"]=esp_spiram_is_initialized()?esp_spiram_get_size():0;
    o["device"]=apName;o["version"]=VERSION;o["revision"]=config.revision;
    o["name"]=config.name;o["clock"]=wallTime();o["restoring"]=restorePending;
    o["storage"]=eventStorageReady && book && !storageError;
    qCmd.call([&]{
    bodyView(o["body"].to<JsonObject>(),touchNow());
    o["mode"]=config.mode;o["heart"]=heart.state();o["bpm"]=heart.bpm(now);
    o["fault"]=bool(heart.fault);o["paused"]=maintenance();
    o["masking"]=now<heart.quietUntil || Gen2::heartBusy();
    Modules::status(o["modules"].to<JsonObject>());
    });
    o["ai"]=inbox.connected(now)?External:apiReady(now)?Model:Local;
    o["api"]=!config.api?"off":WiFi.status()!=WL_CONNECTED?"wifi":!systemWallTime()?"clock":apiState;
    o["waiting"]=inbox.count;
    if(inbox.count){o["owner"]=inbox.jobs[0].owner;o["action"]=inbox.jobs[0].rule.label;}
    o["dropped"]=inbox.dropped+eventDrops.load()+Rtos::missed.load();
    o["recentVersion"]=historyRevision;
    const unsigned recent=book&&!restorePending?book->phone.count:0;
    o["recentCount"]=recent;
    if(recent){
        const auto& entry=book->phone.items[0];
        auto latest=o["latest"].to<JsonObject>();
        latest["label"]=entry.label;latest["source"]=entry.source;
        latest["age"]=(stamp(now)-entry.at)/1000;
    }
    o["freeRam"]=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    o["minRam"]=heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    o["psram"]=ESP.getFreePsram();o["maxLoopMs"]=longestLoop.load();
    moodView(o,now);
    qCmd.call([&]{
    int angle=-1;
    o["reference"]=Gen2::osPose(angle);o["angle"]=angle;
    o["orientation"]=Gen2::currentOrientation();
    auto inputs=o["inputs"].to<JsonArray>();
    for(int i=0;i<Channels;i++) if(channels[i].configured&&channels[i].kind==DeviceKind::PRESSURE){
        auto c=inputs.add<JsonObject>();c["id"]=i;c["name"]=channels[i].name;
        c["enabled"]=body.devices.bound(i);c["on"]=channels[i].on;
        c["line"]=channels[i].mux;c["masked"]=0;
        for(int slot=0;slot<Channels;slot++)if(config.parts[slot].channel==i){
            c["slot"]=slot;c["part"]=partName(slot);
            c["masked"]=body.detector.inputs[slot].maskedStarts;
        }
        if(fresh(i,now)){c["raw"]=readings[i].raw;c["pressed"]=touches[i].active&&!touches[i].simulated;}
    }
    });
}
static void historyPage(JsonObject o,uint64_t now,unsigned offset){
    trim(now);
    auto logs=o["items"].to<JsonArray>();
    unsigned count=book&&!restorePending?book->phone.count:0;
    o["total"]=count;
    for(unsigned i=offset;i<count && i<offset+12;i++){
        const Entry& e=book->phone.items[i];auto item=logs.add<JsonObject>();
        details(item,e,now);
        item["source"]=e.source;item["owner"]=e.owner;item["mood"]=e.mood;
        item["level"]=e.level;item["minutes"]=e.minutes;item["beat"]=e.beat;
    }
}
// HTTP owns the socket. The behavior owner consumes the already-parsed
// request and returns a response value, never sending bytes from a driver.
struct Receipt {String id;Result outcome=Result::None;};
static Receipt receipts[Inbox::Capacity];
static unsigned receiptHead=0;
struct Request {
    String raw,auth,view;
    bool post=false;
    int offset=0,status=500;
    JsonDocument response;
    void sendJson(int code,const JsonDocument& doc){status=code;response.set(doc);}
    void fail(const char* msg,int code=400){
    JsonDocument out;out["error"]=msg;sendJson(code,out);
}
static const char* commit(JsonVariantConst v,JsonObject out,uint64_t now,bool rotate,bool importing){
    if(v["revision"]!=config.revision) return "设置已更新，请重新读取";
    std::unique_ptr<Profile> next(new(std::nothrow) Profile(config));
    if(!next) return "内存不足";
    if(!rotate){
        const char* error=parseProfile(v,*next);
        if(error) return error;
    }else if(!next->external) return "请先开启外部 AI 并保存";
    if(importing){
        // A shared pack may replace behavior, never hardware, permissions or secrets.
        next->mode=Off;next->immediate=false;next->ttl=config.ttl;next->bpm=config.bpm;
        next->external=false;next->api=false;
        memcpy(next->key,config.key,sizeof(config.key));memcpy(next->url,config.url,sizeof(config.url));
        memcpy(next->model,config.model,sizeof(config.model));
        next->phoneMinutes=config.phoneMinutes;next->aiMinutes=config.aiMinutes;
        next->phoneCount=config.phoneCount;next->aiCount=config.aiCount;
        memcpy(next->parts,config.parts,sizeof(config.parts));
    }
    bool issue=next->external && (!config.external || rotate);
    if(issue) randomHex().toCharArray(next->client,sizeof(next->client));
    if(!next->external) memset(next->client,0,sizeof(next->client));
    if(next->external && strlen(next->client)!=32) return "生成授权码失败";
    next->revision++;
    restore(now,true);
    if(!saveImage(ProfilePath,*next)) return "无法写入角色设置，请检查存储";
    if(next->mode!=config.mode)qCmd.call([]{heart.pause();});
    if(!next->external || issue || strcmp(config.name,next->name) || strcmp(config.character,next->character)){
        inbox.lease=0;session="";
    }
    if(importing){
        if(book)book->ai.count=0;
        mood=Mood();qCmd.call([]{motorMood=Mood();});++historyRevision;
    }
    ++gatewayRevision;
    config=*next;
    restartInputs();
    for(auto& t:nextVirtual) t=0;
    retryAt=0;apiState="idle";
    if(issue) out["clientKey"]=String(config.client);
    trim(now);flush(now);
    return nullptr;
}
bool readBody(JsonDocument& doc,unsigned maxBytes){
    const String& body=raw;
    if(!body.length()||body.length()>maxBytes||deserializeJson(doc,body,DeserializationOption::NestingLimit(6))
       || !doc.is<JsonObject>()){fail("请求格式或大小错误");return false;}
    return true;
}
void phone(){
    JsonDocument out;
    auto result=out.to<JsonObject>();
    bool includeProfile=false;
    uint64_t now=touchNow();
    if(post){
        JsonDocument in;
        if(!readBody(in,12288)) return;
        String op=in["op"]|"";
        if(op=="gateway"){
            const char* error=changeGateway(in.as<JsonVariantConst>());
            if(error){fail(error,409);return;}
            if(gateway)startBridge();
        }else if(op=="module"){
            if(!kernel.supports(Accessories)){fail("扩展驱动未注册",409);return;}
            const char* error=nullptr;
            if(!qCmd.call([&]{error=Modules::command(in["command"],maintenance()||Rtos::inhibit.load());},true)){
                fail("设备繁忙",503);return;
            }
            if(error){fail(error,409);return;}
        }else if(op=="stop"){
            includeProfile=true;
            Rtos::stopNow();
            qCmd.call([]{physicalProfile.mode=Off;heart.pause();});
            // An in-flight decision may still change mood. Never carry its
            // permission to pulse across an explicit stop.
            for(unsigned i=0;i<inbox.count;i++) inbox.jobs[i].rule.beat=false;
            if(config.mode!=Off){
                config.mode=Off;++config.revision;
                if(!saveImage(ProfilePath,config)){storageError=true;qCmd.call([]{heart.lock("storage");});fail("已暂停，关闭模式写入失败",503);return;}
                flush(now);
            }
        }else if(Rtos::paused.load()){fail("试读、校准或升级期间暂停互动",409);return;}
        else if(op=="touch"){
            int i;
            if(!number(in["index"],i,0,2)){fail("未知动作");return;}
            if(now<nextVirtual[i]){fail("动作冷却中",429);return;}
            if(!enqueue(now,config.virtuals[i],i+1)){fail("正在处理其他动作，稍后重试",429);return;}
            nextVirtual[i]=now+config.virtuals[i].cooldown;
            process(now);
        }else if(op=="save"||op=="rotate"||op=="import"){
            const char* error=commit(in["config"],result,now,op=="rotate",op=="import");
            if(error){fail(error,409);return;}
            includeProfile=true;
        }else if(op=="retry"){
            bool ok=false;qCmd.call([&]{ok=heart.retry();});
            if(!ok){fail("驱动检查未通过，请检查 J3、电源和接线",409);return;}
        }else if(op=="test"){
            if(!config.api || WiFi.status()!=WL_CONNECTED || !systemWallTime()){fail("请先保存 API 配置，连接 Wi-Fi 并等待校时");return;}
            if(inbox.count||!dispatch(config,0,"Connection test only. Return neutral, level 1, minutes 3, beat false.")){
                fail("网络任务繁忙或内存不足，稍后重试",409);return;
            }
        }else{fail("未知操作");return;}
    }else if(view=="config"){
        includeProfile=true;
    }else if(view=="history"){
        historyPage(result,now,offset);sendJson(200,out);return;
    }
    if(includeProfile) profileView(result["config"].to<JsonObject>(),config);
    state(result,touchNow());
    if(out.overflowed()){fail("内存不足",503);return;}
    sendJson(200,out);
}
static void receiptView(JsonDocument& out,const Receipt& r){
    out["accepted"]=true;out["id"]=r.id;out["output"]=describe(r.outcome);
}
// A dedicated capability. Device administrators and archive clients never
// receive this bearer on a status read, and this bearer cannot edit settings.
void client(){
    if(!config.external||!*config.client||auth!=String("Bearer ")+config.client){
        fail("Unauthorized",401);return;
    }
    JsonDocument in,out;
    if(!readBody(in,1024)) return;
    uint64_t now=touchNow();expire(now);
    String op=in["op"]|"", key=in["session"]|"";
    if(!in["v"].isNull() && in["v"]!=1){fail("Unsupported protocol",400);return;}
    out["v"]=1;
    if(op=="open"){
        if(inbox.connected(now)){fail("Session occupied",409);return;}
        session=randomHex();
        if(session.length()!=32){fail("Session unavailable",503);return;}
        hostTools.reset();
        for(auto& r:receipts)r.id="";
        out["session"]=session;
        out["ttl_ms"]=config.ttl;
        out["capabilities"].to<JsonArray>().add("mood.decide");
        if(config.mode==Interaction && kernel.supports(Beat) && Rtos::powerOK.load() && !Rtos::inhibit.load())out["capabilities"].add("heartbeat.request");
    }else if(!inbox.connected(now)||session!=key){fail("Expired session",409);return;}
    else if(op=="close"){
        detach(now);out["closed"]=true;sendJson(200,out);return;
    }else if(op=="body.get_state" || op=="body.get_capabilities" || op=="haptic.play" || op=="haptic.result"){
        if(in["v"]!=1){fail("Expected protocol v1");return;}
        hostTools.reply(op,in.as<JsonVariantConst>(),out);
        sendJson(200,out);return;
    }else if(op=="decide" || op=="result"){
        const String ref=in["id"]|"";
        for(const auto& r:receipts)if(ref.length() && r.id==ref){
            receiptView(out,r);out["replayed"]=true;sendJson(200,out);return;
        }
        if(op=="result"){fail("Unknown result",404);return;}
        uint16_t ttl=config.ttl;
        if(in["v"]==1 || !in["ttl_ms"].isNull()){
            if(!number(in["ttl_ms"],ttl,1,65535)){fail("Invalid ttl_ms");return;}
            if(ttl>config.ttl)ttl=config.ttl;
        }
        Decision d;
        if(Rtos::paused.load() || !inbox.count || inbox.jobs[0].epoch!=epoch.load() || !inbox.accepts(now,External,inbox.jobs[0].id) ||
           idOf(inbox.jobs[0])!=(in["id"]|"")){fail("Stale decision",409);return;}
        if(!d.parse(in["decision"])){fail("Invalid decision");return;}
        Receipt& receipt=receipts[receiptHead++%Inbox::Capacity];
        receipt.id=ref;receipt.outcome=complete(now,d,ttl);receiptView(out,receipt);
    }else if(op!="poll"){fail("Unknown operation");return;}
    inbox.lease=now+15000;
    out["leaseMs"]=15000;
    if(!Rtos::paused.load() && inbox.count && inbox.jobs[0].epoch==epoch.load() && inbox.jobs[0].owner==External)
        context(out["pending"].to<JsonObject>(),now);
    else out["pending"]=nullptr;
    sendJson(200,out);
}
};
static void fail(const char* msg,int code){
    JsonDocument out;out["error"]=msg;sendJson(code,out);
}
static void exchange(bool ai){
    if(!originOK() || (!ai && web.header("X-Setup-Token")!=token)){fail("需要设备配对令牌",403);return;}
    Request req;
    req.raw=web.arg("plain");req.auth=web.header("Authorization");
    req.post=web.method()==HTTP_POST;req.view=web.arg("view");req.offset=web.arg("offset").toInt();
    if(!Rtos::qWeb.call([&]{if(ai)req.client();else req.phone();},true)){fail("系统繁忙",503);return;}
    sendJson(req.status,req.response);
}
static void routes(){
    web.on("/api/os/media",HTTP_GET,[]{
        if(!originOK()||web.header("X-Setup-Token")!=token){fail("需要配对",403);return;}
        size_t size;
        const char* type;
        uint8_t* data=nullptr;
        qCmd.call([&]{data=Modules::copyMedia(size,type);});
        if(!data){fail("媒体尚未就绪或已清除",404);return;}
        web.sendHeader("Cache-Control","no-store");
        web.send_P(200,type,reinterpret_cast<const char*>(data),size);free(data);
    });
    web.on("/os",HTTP_GET,[]{
        web.sendHeader("Content-Encoding","gzip");web.sendHeader("Cache-Control","no-store");
        web.send_P(200,"text/html; charset=utf-8",(const char*)OS_PAGE_GZIP,sizeof(OS_PAGE_GZIP));
    });
    web.on("/api/os",HTTP_GET,[]{exchange(false);});
    web.on("/api/os",HTTP_POST,[]{exchange(false);});
    web.on("/api/os/ai",HTTP_POST,[]{exchange(true);});
}
}

#include "ws_bridge.h"
