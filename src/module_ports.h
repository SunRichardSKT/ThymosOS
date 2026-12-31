// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "module_logic.h"

namespace Modules {
// J9 SC16IS752, 1.8432 MHz oscillator. GPIO0/2 are EN, GPIO1/3 FAULT_N.
// Read both FIFOs from the main loop, after the pressure mux has closed.
template<class IO> class Bridge {
    uint8_t gates=0;
    bool write(uint8_t reg,int ch,uint8_t v){return IO::put((reg<<3)|(ch<<1),&v,1);}
    bool read(uint8_t reg,int ch,uint8_t& v){return IO::get((reg<<3)|(ch<<1),&v,1);}
public:
    bool opened=false;
    unsigned errors[2]={};
    bool set(uint8_t enable){
        if(!opened)return false;
        if(enable==gates)return true;
        if(!write(11,0,enable))return false;
        gates=enable;return true;
    }
    bool open(){
        uint8_t scratch;
        if(!write(7,0,0x53)||!read(7,0,scratch)||scratch!=0x53)return false;
        gates=0;
        if(!write(14,0,0)||!write(11,0,0)||!write(10,0,5)||!write(11,0,0))return false;
        for(int ch=0;ch<2;ch++){
            if(!write(3,ch,0x80)||!write(0,ch,12)||!write(1,ch,0)||
               !write(3,ch,3)||!write(1,ch,0)||!write(2,ch,7))return false;
        }
        opened=true;return true;
    }
    bool pins(uint8_t& flags){
        uint8_t dir;
        return opened && read(10,0,dir) && dir==5 && read(11,0,flags) && (flags&5)==gates;
    }
    void close(){
        if(opened)write(11,0,0);
        gates=0;opened=false;
    }
    bool send(int ch,const Frame& f){
        uint8_t room,b[Frame::Size];
        f.encode(b);
        return read(8,ch,room)&&room>=sizeof b&&room<=64&&IO::put(ch<<1,b,sizeof b);
    }
    bool poll(int ch,Link& link,uint32_t now){
        uint8_t status,count,buf[32];
        if(!read(5,ch,status))return false;
        if(status&0x9e){
            ++errors[ch];link.decoder=Decoder();link.seen=false;
            return write(2,ch,3); // discard this channel's invalid RX FIFO only
        }
        if(!(status&1))return true;
        if(!read(9,ch,count)||count>64)return false;
        if(count>sizeof buf)count=sizeof buf;
        if(count && !IO::get(ch<<1,buf,count))return false;
        for(int i=0;i<count;i++)link.accept(now,ch+1,buf[i]);
        return true;
    }
};
}
