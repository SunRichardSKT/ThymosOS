// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
namespace Rtos {
using Tick=void(*)();
enum Job { Safety,Device,Audio,Body,Dispatch,Behavior,Power,Bridge,Web,Storage,Count };
struct Spec {const char* name;uint8_t priority;uint16_t stack;};
extern const Spec spec[Count];
extern TaskHandle_t tasks[Count];
extern std::atomic<uint32_t> missed;
extern std::atomic<bool> inhibit;
extern std::atomic<bool> ready;
extern std::atomic<bool> powerOK;
extern std::atomic<bool> paused;
void launch(Job job,TaskFunction_t run);
void notify(Job job,uint32_t bits=1);
void IRAM_ATTR faultISR();
void setFaultInput(int gpio);
void startSafety();
void startPower();
void watchDevice();
void stopNow();
uint32_t takeStops();

// A call sends a borrowed, typed operation, never a copied std::function.
// The caller retains its stack until completion. Owners never call upstream.
// web -> behavior -> device. Storage never calls another owner.
class Mailbox {
    struct Request {void (*run)(void*);void* data;SemaphoreHandle_t done;};
    QueueHandle_t queue=nullptr;
    Job owner=Count;
public:
    void create(Job job,unsigned depth);
    bool service(TickType_t wait);
    template<class F> bool call(F fn,bool optional=false){
        if(!queue || !tasks[owner] || xTaskGetCurrentTaskHandle()==tasks[owner]){fn();return true;}
        StaticSemaphore_t slot{};
        SemaphoreHandle_t done=xSemaphoreCreateBinaryStatic(&slot);
        Request r{[](void* ptr){(*static_cast<F*>(ptr))();},&fn,done};
        if(xQueueSend(queue,&r,optional?0:portMAX_DELAY)!=pdTRUE){
            missed.fetch_add(1);return false;
        }
        xSemaphoreTake(done,portMAX_DELAY);
        return true;
    }
};
extern Mailbox qCmd,qWeb,qSave;
template<class T> QueueHandle_t makeQueue(int n){
    static_assert(__is_trivially_copyable(T),"Queue items must be plain values");
    QueueHandle_t q=xQueueCreate(n,sizeof(T));
    if(!q)abort();
    return q;
}
}
