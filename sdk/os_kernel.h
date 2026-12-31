// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>
#include <string.h>
namespace Thymos {
// A component owns one board resource for its lifetime. Drivers in a shared
// bus group (mux, serial bridge) arbitrate their individual lanes internally.
enum Capability : uint16_t {
    Pressure=1, ContactEdges=2, Orientation=4, Beat=8, CancelBeat=16, Accessories=32
};
enum class Resource : uint8_t { PressureBanks, InternalImu, HeartPort, Expansion };
struct Frame {
    uint64_t now;
    bool paused;
    uint8_t mood;
    int angle=-1;
    bool reference=false, blanking=false;
};
struct Power {
    uint16_t idle=0,typical=0,peak=0;
    bool valid() const {return peak && idle<=typical && typical<=peak;}
};
struct Driver {
    const char* id;
    Resource resource;
    uint16_t offers, needs;
    bool (*start)();
    void (*poll)(Frame&);
    void (*stop)();
    Power power{};
};
enum class Registration { Ready, Invalid, Conflict, Dependency, Budget, Full, Failed };
class Kernel {
    static constexpr unsigned Capacity=8;
    Driver entries[Capacity]{};
    unsigned used=0;
    uint16_t granted=0;
public:
    uint16_t reserve=0,limit=0;
    explicit Kernel(uint16_t budget=0):limit(budget){}
    Kernel(const Kernel&)=delete;
    Kernel& operator=(const Kernel&)=delete;
    unsigned size() const {return used;}
    const Driver& operator[](unsigned index) const {return entries[index];}
    bool supports(uint16_t caps) const {return (granted&caps)==caps;}
    Registration install(const Driver& driver){
        if(!driver.id || !*driver.id || !driver.offers || !driver.start || !driver.poll || !driver.stop)
            return Registration::Invalid;
        if(!supports(driver.needs))return Registration::Dependency;
        for(unsigned i=0;i<used;i++){
            const auto& other=entries[i];
            if(!strcmp(driver.id,other.id) || driver.resource==other.resource ||
               (driver.offers&other.offers))return Registration::Conflict;
        }
        const Power& p=driver.power;
        if((p.idle || p.typical || p.peak) && (!p.valid() || p.peak>limit-reserve))return Registration::Budget;
        if(used==Capacity)return Registration::Full;
        if(!driver.start()){driver.stop();return Registration::Failed;}
        entries[used++]=driver;
        granted|=driver.offers;
        reserve+=p.peak;
        return Registration::Ready;
    }
    void tick(Frame& frame) const {
        for(unsigned i=0;i<used;i++)entries[i].poll(frame);
    }
    void shutdown(){
        while(used)entries[--used].stop();
        granted=0;reserve=0;
    }
};
}
