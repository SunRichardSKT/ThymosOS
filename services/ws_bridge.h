// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <esp_websocket_client.h>
namespace Thymos {
// The transport accepts only the same leased AI messages as /api/os/ai.
// It never exposes the administrator, archive or raw device interfaces.
struct WireMessage {char text[1025];};
static QueueHandle_t wireMessages=nullptr;
static std::atomic<bool> reconnect{false};
static void socketEvent(void*,esp_event_base_t,int32_t event,void* raw){
    if(event==WEBSOCKET_EVENT_CONNECTED){gatewayOnline.store(true);return;}
    if(event==WEBSOCKET_EVENT_DISCONNECTED || event==WEBSOCKET_EVENT_CLOSED || event==WEBSOCKET_EVENT_ERROR){
        gatewayOnline.store(false);reconnect.store(true);return;
    }
    if(event!=WEBSOCKET_EVENT_DATA)return;
    auto& data=*static_cast<esp_websocket_event_data_t*>(raw);
    if(data.op_code>=8)return; // control frames
    WireMessage message{};
    if(data.op_code!=1 || data.data_len<=0 || data.data_len>1024 || data.payload_offset ||
       data.payload_len!=data.data_len || memchr(data.data_ptr,0,data.data_len)){
        reconnect.store(true);return;
    }
    memcpy(message.text,data.data_ptr,data.data_len);
    if(!xQueueSend(wireMessages,&message,0))reconnect.store(true);
}
static void wsTick(){
    static unsigned current=0;
    static uint64_t retry=0;
    static esp_websocket_client_handle_t socket=nullptr;
    static std::unique_ptr<Gateway> active;
    static String authorization,lease;
    if(socket && (reconnect.load() || current!=gatewayRevision.load() ||
       WiFi.status()!=WL_CONNECTED || otaActive || otaCommitted)){
        esp_websocket_client_stop(socket);esp_websocket_client_destroy(socket);
        socket=nullptr;gatewayOnline.store(false);
        Rtos::qWeb.call([]{if(lease.length() && session==lease)detach(touchNow());});
        xQueueReset(wireMessages);
        lease="";authorization="";active.reset();retry=touchNow()+4000;
    }
    if(!socket){
        if(touchNow()<retry || !systemWallTime() || WiFi.status()!=WL_CONNECTED || otaActive || otaCommitted)return;
        retry=touchNow()+5000;
        Rtos::qWeb.call([]{
            current=gatewayRevision.load();
            if(config.external && *config.client && gateway)active.reset(new(std::nothrow) Gateway(*gateway));
            else active.reset();
        });
        if(!active || !active->pem[0] || !active->credential[0])return;
        if(!wireMessages)wireMessages=Rtos::makeQueue<WireMessage>(2);
        esp_websocket_client_config_t options{};
        authorization=String("Authorization: Bearer ")+active->credential+"\r\n";
        options.uri=active->address;options.cert_pem=active->pem;options.headers=authorization.c_str();
        options.disable_auto_reconnect=true;options.task_prio=8;options.task_stack=6144;options.buffer_size=2048;
        reconnect.store(false);
        socket=esp_websocket_client_init(&options);
        if(!socket)return;
        if(esp_websocket_register_events(socket,WEBSOCKET_EVENT_ANY,socketEvent,nullptr)!=ESP_OK ||
           esp_websocket_client_start(socket)!=ESP_OK)reconnect.store(true);
        return;
    }
    WireMessage message;
    if(!xQueueReceive(wireMessages,&message,0))return;
    Request req;req.raw=message.text;
    if(!Rtos::qWeb.call([&]{
        if(!config.external || current!=gatewayRevision.load())return;
        JsonDocument packet;
        if(deserializeJson(packet,req.raw) || packet["v"]!=1){req.fail("Expected v1",400);return;}
        if(packet["op"]!="open" && (!lease.length() || packet["session"]!=lease)){
            req.fail("Session required",409);return;
        }
        req.auth=String("Bearer ")+config.client;
        req.client();
        if(req.response["session"].is<const char*>())lease=req.response["session"].as<String>();
        if(req.response["closed"]==true)lease="";
    },true)){reconnect.store(true);return;}
    if(current!=gatewayRevision.load() || !gatewayOnline.load())return;
    req.response["status"]=req.status;
    String reply=encode(req.response);
    if(req.response.overflowed() || !reply.length() ||
       esp_websocket_client_send_text(socket,reply.c_str(),reply.length(),pdMS_TO_TICKS(800))!=int(reply.length()))
        reconnect.store(true);
}
}
