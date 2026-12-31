// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

// Wire protocol shared by the S3 and the intelligent modules. No struct casts.
namespace Modules {
enum Kind : uint8_t { Eyes=1, Motion=2, Heat=3 };
enum Op : uint8_t { Query=1, Set=2, Stop=3, Status=4 };
enum Flags : uint8_t { Ready=1, Calibrated=2, Fault=4, Output=8 };
struct Frame {
    uint8_t kind=0, op=0, seq=0, flags=0;
    int16_t value[4]={};
    static constexpr int Size=16;
    static uint8_t crc(const uint8_t* b){
        uint8_t x=0;
        for(int i=0;i<Size-1;++i){
            x^=b[i];
            for(int k=0;k<8;++k)x=uint8_t(x&128?(x<<1)^7:x<<1);
        }
        return x;
    }
    void encode(uint8_t* b)const{
        b[0]=0xa5;b[1]=0x5a;b[2]=1;b[3]=kind;b[4]=op;b[5]=seq;b[6]=flags;
        for(int i=0;i<4;i++){
            b[7+i*2]=uint8_t(value[i]);b[8+i*2]=uint16_t(value[i])>>8;
        }
        b[15]=crc(b);
    }
};
struct Decoder {
    uint8_t b[Frame::Size]={},n=0;
    bool feed(uint8_t c,Frame& f){
        if(!n && c!=0xa5)return false;
        if(n==1 && c!=0x5a){n=c==0xa5;return false;}
        b[n++]=c;
        if(n!=sizeof b)return false;
        if(b[2]!=1 || Frame::crc(b)!=b[15]){
            int i=1;
            while(i<n && (b[i]!=0xa5 || (i+1<n && b[i+1]!=0x5a)))++i;
            n-=i;memmove(b,b+i,n);return false;
        }
        n=0;f.kind=b[3];f.op=b[4];f.seq=b[5];f.flags=b[6];
        for(int i=0;i<4;i++)f.value[i]=int16_t(uint16_t(b[7+i*2])|(uint16_t(b[8+i*2])<<8));
        return true;
    }
};
struct Link {
    Decoder decoder;
    Frame last,command;
    uint32_t sent=0,reply=0,started=0,duration=0;
    bool waiting=false,seen=false,running=false,first=true;
    uint8_t seq=0;
    bool online(uint32_t now)const{return seen && now-reply<600;}
    bool usable(uint32_t now,uint8_t kind)const{
        if(!online(now)||!(last.flags&Ready)||(last.flags&Fault)||last.kind!=kind)return false;
        if(kind==Eyes)return true;
        if(!(last.flags&Calibrated))return false;
        if(kind==Motion)return true;
        // Two valid probes and a commissioned limit from the local controller.
        return last.value[2]>0 && last.value[0]>=0 && last.value[1]>=0 &&
               last.value[0]<last.value[2] && last.value[1]<last.value[2];
    }
    bool accept(uint32_t now,uint8_t kind,uint8_t c){
        Frame f;
        if(!decoder.feed(c,f)||!waiting||now-sent>=200||f.kind!=kind||f.op!=Status||f.seq!=seq)return false;
        waiting=false;seen=true;reply=now;last=f;return true;
    }
    bool start(uint32_t now,uint8_t kind,const int16_t* values,uint32_t ms){
        if(!usable(now,kind)||!ms||ms>60000)return false;
        for(int i=0;i<4;i++){
            if(kind==Motion && (values[i]<-1000||values[i]>1000))return false;
        }
        if(kind==Heat && (values[0]<=0 || values[0]>last.value[2]))return false;
        if(kind==Eyes && (values[0]<0||values[0]>7||values[1]<-100||values[1]>100||
                          values[2]<-100||values[2]>100||values[3]<0||values[3]>100))return false;
        memcpy(command.value,values,sizeof command.value);
        started=now;duration=ms;running=true;first=true;return true;
    }
    bool expired(uint32_t now,uint8_t kind)const{
        return running && (now-started>=duration || !usable(now,kind) ||
            (kind==Heat && command.value[0]>last.value[2]));
    }
    void stop(){running=false;first=true;waiting=false;command=Frame();}
    Frame make(uint32_t now,uint8_t kind,uint8_t op){
        Frame f=op==Set?command:Frame();
        f.kind=kind;f.op=op;f.seq=++seq;sent=now;waiting=true;first=false;
        return f;
    }
};
struct Proximity {
    bool near=false;
    int mm=-1,limit=400;
    void read(int distance){
        mm=distance;
        if(mm<=0 || mm>=limit+100)near=false;
        else if(mm<=limit)near=true;
    }
};
struct Badge {
    int16_t ref[4][3]={},raw[3]={};
    uint8_t saved=0;
    int match=-1;
    void learn(int i){
        if(i<0||i>3)return;
        memcpy(ref[i],raw,sizeof raw);saved|=1<<i;
    }
    // Slot zero is the installed background. Reject ambiguous/unseen fields.
    void classify(){
        match=-1;
        if(!(saved&1))return;
        int64_t best=INT64_MAX,next=INT64_MAX;
        for(int i=0;i<4;i++)if(saved&(1<<i)){
            int64_t d=0;
            for(int j=0;j<3;j++){int64_t v=raw[j]-ref[i][j];d+=v*v;}
            if(d<best){next=best;best=d;match=i;}else if(d<next)next=d;
        }
        if(best>int64_t(1000)*1000 || next-best<2500 || next<best*2)match=-1;
    }
};
struct Lights {
    uint8_t color[12]={};
    void paint(uint8_t mood,int level,uint32_t ms,bool breathe,int badge){
        static const uint8_t palette[][3]={{88,175,135},{255,147,40},{40,132,195},{70,188,148},{255,72,16},{247,92,113}};
        const auto& rgb=palette[badge>0&&badge<=3?badge:mood<6?mood:0];
        int scale=breathe?50+abs(1500-int(ms%3000))/30:100;
        for(int i=0;i<12;i++)color[i]=rgb[i%3]*level*scale/10000;
    }
};
inline bool jpeg(const uint8_t* b,size_t size){
    return size>=4 && b[0]==0xff && b[1]==0xd8 && b[size-2]==0xff && b[size-1]==0xd9;
}
}
