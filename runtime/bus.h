// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "tasks.h"
#include "pipeline.h"
namespace Thymos {
using Rtos::qCmd;
using Rtos::qSave;
static QueueHandle_t qEdge,latestSample,qEvent,qRule,qMonitor,qProfile;
static std::atomic<uint32_t> epoch{1},dispatched{0},edgeDrops{0},eventDrops{0},longestLoop{0};
static std::atomic<bool> monitor{true};
static std::atomic<bool> storageError{false};
static Profile physicalProfile;
static Mood motorMood;
static void initQueues(){
    qCmd.create(Rtos::Device,CONFIG_THYMOS_CMD_DEPTH);
    qSave.create(Rtos::Storage,4);
    Rtos::qWeb.create(Rtos::Behavior,4);
    qEdge=Rtos::makeQueue<Sample>(4);
    latestSample=Rtos::makeQueue<Sample>(1);
    qProfile=Rtos::makeQueue<Profile>(1);
    qEvent=Rtos::makeQueue<Trigger>(CONFIG_THYMOS_EVENT_DEPTH);
    qRule=Rtos::makeQueue<Trigger>(CONFIG_THYMOS_EVENT_DEPTH);
    qMonitor=Rtos::makeQueue<Trigger>(1);
}
static void recognize(void*){
    static Profile profile;
    static Recognition recognition;
    static Sample input;
    uint32_t version=0;
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        if(xQueueReceive(qProfile,&profile,0))version=profile.revision;
        // Consume transitions before the coalesced level. Sequence numbers
        // reject an older mailbox snapshot after draining the edge queue.
        while(xQueueReceive(qEdge,&input,0) || xQueueReceive(latestSample,&input,0)){
            if(input.epoch!=version || version!=epoch.load())continue;
            Trigger event;
            if(recognition.step(profile,input,event) && !xQueueSend(qEvent,&event,0))++eventDrops;
        }
    }
}
static void dispatchEvents(void*){
    for(;;){
        Trigger event;
        if(!xQueueReceive(qEvent,&event,portMAX_DELAY) || event.epoch!=epoch.load())continue;
        event.sequence=++dispatched;
        if(!xQueueSend(qRule,&event,0))++eventDrops;
        if(monitor.load())xQueueOverwrite(qMonitor,&event);
    }
}
}
