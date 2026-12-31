// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <SPI.h>
#include <driver/i2s.h>
#include "module_logic.h"

namespace Modules {
// One explicit capture at a time. Its only backing store is volatile PSRAM.
class Media {
    enum Task { Idle, Recording, Playing, Draining, CameraBoot, Format, Resolution, Capture, Wait, Fetch };
    static constexpr unsigned Samples=48000*2;
    Task job=Idle;
    uint8_t* buffer=nullptr;
    size_t count=0,total=0;
    uint32_t started=0,at=0;
    bool audio=false,photo=false;
    static void select(){
        SPI.beginTransaction(SPISettings(4000000,MSBFIRST,SPI_MODE0));
        digitalWrite(39,LOW);
    }
    static void release(){digitalWrite(39,HIGH);SPI.endTransaction();}
    static uint8_t read(uint8_t reg){
        select();SPI.transfer(reg);SPI.transfer(0);uint8_t v=SPI.transfer(0);release();return v;
    }
    static void write(uint8_t reg,uint8_t v){
        select();SPI.transfer(reg|0x80);SPI.transfer(v);release();
    }
    void close(){
        if(job>=CameraBoot){digitalWrite(47,LOW);SPI.end();pinMode(39,OUTPUT);digitalWrite(39,HIGH);}
        else if(job!=Idle){digitalWrite(21,LOW);i2s_driver_uninstall(I2S_NUM_0);}
        job=Idle;
    }
    void finish(uint32_t now){
        audio=job==Recording || job==Draining;photo=!audio;
        close();at=now;
    }
    bool allocate(size_t n){
        buffer=(uint8_t*)heap_caps_calloc(1,n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(!buffer){reset("memory");return false;}
        total=n;return true;
    }
    void wavHeader(){
        uint32_t riff=total-8,bytes=total-44;
        memcpy(buffer,"RIFF",4);memcpy(buffer+4,&riff,4);
        memcpy(buffer+8,"WAVEfmt ",8);
        const uint32_t pcm[]={16,0x10001,48000,96000,0x100002};
        memcpy(buffer+16,pcm,sizeof pcm);memcpy(buffer+36,"data",4);memcpy(buffer+40,&bytes,4);
    }
    // Arducam Mega B0400 QVGA JPEG. Never spin waiting for a missing sensor.
    void camera(uint32_t now){
        if(now-started>4500){reset("timeout");return;}
        if(job!=Fetch && now-at<10)return;
        at=now;
        if(job==CameraBoot){
            if(now-started<350)return;
            const uint8_t id=read(0x40);
            if(id!=0x82 && id!=0x84 && id!=0x86){if(now-started>1800)reset("camera_id");return;}
            job=Format;
        }
        if(job<=Capture && (read(0x44)&3)!=2)return;
        switch(job){
            case Format:write(0x20,1);job=Resolution;break;
            case Resolution:write(0x21,3);job=Capture;break;
            case Capture:write(0x04,1);write(0x04,2);job=Wait;break;
            case Wait:{
                if(!(read(0x44)&4))return;
                size_t n=read(0x45)|(unsigned(read(0x46))<<8)|(unsigned(read(0x47))<<16);
                if(n<4 || n>256*1024){reset("length");return;}
                if(allocate(n))job=Fetch;
                break;
            }
            case Fetch:{
                size_t n=total-count;if(n>1024)n=1024;
                select();SPI.transfer(0x3c);if(!count)SPI.transfer(0);
                SPI.transferBytes(nullptr,buffer+count,n);release();count+=n;
                if(count==total){
                    if(jpeg(buffer,total))finish(now);else reset("bad_jpeg");
                }
                break;
            }
            default:break;
        }
    }
    void sound(uint32_t now){
        if(now-started>3500){reset("timeout");return;}
        if(job==Draining){if(now-at>=65)finish(now);return;}
        size_t n=Samples-count,bytes=0;if(n>256)n=256;
        int16_t* pcm=(int16_t*)(buffer+44);
        // 32 bit stereo, microphone on the left. Duplicate mono on playback.
        static int32_t pair[512];
        if(job==Recording){
            if(i2s_read(I2S_NUM_0,pair,n*8,&bytes,0)!=ESP_OK){reset("i2s");return;}
            for(size_t i=0;i<bytes/8;i++){
                int16_t s=pair[i*2]>>16;pcm[count+i]=s;
                int p=abs(int(s));if(p>peak)peak=p;
            }
        }else{
            for(size_t i=0;i<n;i++)pair[i*2]=pair[i*2+1]=int32_t(pcm[count+i])*16384;
            if(i2s_write(I2S_NUM_0,pair,n*8,&bytes,0)!=ESP_OK){reset("i2s");return;}
        }
        count+=bytes/8;
        if(count==Samples){
            if(job==Recording){if(!peak)reset("silent");else finish(now);}
            else {job=Draining;at=now;}
        }
    }
public:
    int peak=0;
    const char* error=nullptr;
    bool busy()const{return job!=Idle;}
    const char* state()const{
        return job>=CameraBoot?"capturing":job==Recording?"recording":busy()?"playing":
               audio?"wav":photo?"jpeg":error?error:"off";
    }
    void reset(const char* reason=nullptr){
        close();free(buffer);buffer=nullptr;
        photo=audio=false;total=count=peak=0;error=reason;
    }
    void snap(){
        reset();pinMode(39,OUTPUT);digitalWrite(39,HIGH);
        SPI.begin(2,42,41,-1);digitalWrite(47,HIGH);
        job=CameraBoot;started=at=millis();
    }
    bool listen(bool play){
        if(play && !audio)return false;
        if(!play){
            reset();
            if(!allocate(44+Samples*2))return false;
            wavHeader();
        }
        i2s_config_t cfg={};
        cfg.mode=i2s_mode_t(I2S_MODE_MASTER|(play?I2S_MODE_TX:I2S_MODE_RX));
        cfg.sample_rate=48000;cfg.bits_per_sample=I2S_BITS_PER_SAMPLE_32BIT;
        cfg.channel_format=I2S_CHANNEL_FMT_RIGHT_LEFT;
        cfg.communication_format=I2S_COMM_FORMAT_STAND_I2S;
        cfg.dma_buf_count=8;cfg.dma_buf_len=256;cfg.tx_desc_auto_clear=true;
        i2s_pin_config_t pins={};
        pins.mck_io_num=-1;pins.bck_io_num=12;pins.ws_io_num=13;
        pins.data_in_num=play?-1:11;pins.data_out_num=play?14:-1;
        if(i2s_driver_install(I2S_NUM_0,&cfg,0,nullptr)!=ESP_OK){reset("i2s");return false;}
        job=play?Playing:Recording;
        if(!play){pinMode(14,OUTPUT);digitalWrite(14,LOW);}
        if(i2s_set_pin(I2S_NUM_0,&pins)!=ESP_OK){reset("i2s");return false;}
        count=0;started=millis();digitalWrite(21,HIGH);return true;
    }
    void tick(uint32_t now){
        if(job>=CameraBoot)camera(now);
        else if(busy())sound(now);
        else if(buffer && now-at>=60000)reset();
    }
    const uint8_t* data()const{return !busy()&&(audio||photo)?buffer:nullptr;}
    size_t size()const{return total;}
    const char* mime()const{return photo?"image/jpeg":"audio/wav";}
};
}
