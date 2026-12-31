// SPDX-License-Identifier: AGPL-3.0-only
#include "tasks.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "sdkconfig.h"
namespace Rtos {
static_assert(configMAX_PRIORITIES>20,"Insufficient FreeRTOS priorities");
const Spec spec[Count]={
    {"safety",20,3072},{"device",17,10240},{"audio",16,4096},
    {"body",13,6144},{"dispatch",11,3072},{"behavior",10,11264},
    {"power",9,3072},{"bridge",8,12288},{"web",6,14336},{"storage",4,7168}
};
TaskHandle_t tasks[Count]{};
Mailbox qCmd,qWeb,qSave;
std::atomic<uint32_t> missed{0};
std::atomic<bool> inhibit{false},ready{false},powerOK{false},paused{true};
static gpio_num_t faultPin=GPIO_NUM_NC;
static std::atomic<uint32_t> lastService{0};
void launch(Job job,TaskFunction_t run){
    const auto& s=spec[job];
    if(xTaskCreate(run,s.name,s.stack,nullptr,s.priority,&tasks[job])!=pdPASS)abort();
}
void Mailbox::create(Job job,unsigned depth){
    owner=job;queue=makeQueue<Request>(depth);
}
bool Mailbox::service(TickType_t wait){
    Request r;
    if(xQueueReceive(queue,&r,wait)!=pdTRUE)return false;
    r.run(r.data);
    xSemaphoreGive(r.done);
    return true;
}
void notify(Job job,uint32_t bits){
    if(tasks[job])xTaskNotify(tasks[job],bits,eSetBits);
}
void IRAM_ATTR faultISR(){
    BaseType_t wake=pdFALSE;
    xTaskNotifyFromISR(tasks[Safety],1,eSetBits,&wake);
    if(wake)portYIELD_FROM_ISR();
}
void setFaultInput(int gpio){faultPin=gpio_num_t(gpio);}
static uint32_t ms(){return uint32_t(esp_timer_get_time()/1000);}
void watchDevice(){lastService.store(ms());}
void stopNow(){notify(Device,1);}
uint32_t takeStops(){
    uint32_t bits=0;xTaskNotifyWait(0,UINT32_MAX,&bits,0);return bits;
}
void startSafety(){
    launch(Safety,[](void*){
        for(;;){
            uint32_t flags=0;
            xTaskNotifyWait(0,UINT32_MAX,&flags,pdMS_TO_TICKS(5));
            bool fault=faultPin!=GPIO_NUM_NC && !gpio_get_level(faultPin);
            uint32_t service=lastService.load();
            bool stalled=ready.load() && service && ms()-service>250;
            if((fault || flags || stalled) && !inhibit.exchange(true))notify(Device,2);
        }
    });
}
void startPower(){
    launch(Power,[](void*){
        for(;;){
#if CONFIG_THYMOS_HEART_GUARD_VERIFIED
            const bool allowed=CONFIG_THYMOS_HEART_MA>0 &&
                CONFIG_THYMOS_HEART_IDLE_MA<=CONFIG_THYMOS_HEART_TYPICAL_MA &&
                CONFIG_THYMOS_HEART_TYPICAL_MA<=CONFIG_THYMOS_HEART_MA &&
                CONFIG_THYMOS_HEART_MA<=CONFIG_THYMOS_PEAK_MA && !inhibit.load();
#else
            const bool allowed=false;
#endif
            if(powerOK.exchange(allowed) && !allowed)stopNow();
            ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(100));
        }
    });
}
}
