// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace Thymos {
struct Gateway {
    char address[192]{},pem[3073]{},credential[97]{};
};
static const char* const GatewayPath="/os-gateway";
static Gateway* gateway=nullptr; // behavior owns the persistent record
static std::atomic<unsigned> gatewayRevision{1};
static std::atomic<bool> gatewayOnline{false};
static void bootGateway(){
    if(!eventStorageReady || !LittleFS.exists(GatewayPath))return;
    std::unique_ptr<Gateway> tmp(new(std::nothrow) Gateway);
    if(tmp && loadImage(GatewayPath,*tmp) && !tmp->address[191] && !tmp->pem[3072] &&
       !tmp->credential[96] && !strncmp(tmp->address,"wss://",6))gateway=tmp.release();
}
static const char* changeGateway(JsonVariantConst v){
    if(v["remove"]==true){
        bool ok=false;
        qSave.call([&]{ok=eventStorageReady && (!LittleFS.exists(GatewayPath)||LittleFS.remove(GatewayPath));});
        if(!ok)return "无法清除网关设置";
        delete gateway;gateway=nullptr;
    }else{
        if(!config.external)return "请先保存外部 AI 开关";
        std::unique_ptr<Gateway> tmp(new(std::nothrow) Gateway);
        if(!tmp || !field(v["address"],tmp->address) || strncmp(tmp->address,"wss://",6) ||
           !endpoint((String("https://")+(tmp->address+6)).c_str()) ||
           !field(v["pem"],tmp->pem) || strncmp(tmp->pem,"-----BEGIN CERTIFICATE-----",27) ||
           !strstr(tmp->pem,"-----END CERTIFICATE-----") ||
           !field(v["credential"],tmp->credential) || strlen(tmp->credential)<24)
            return "请核对 WSS 地址、CA 证书与 24–96 位网关令牌";
        for(auto c:tmp->credential)if(c && (c<33 || c>126))return "令牌只支持可见 ASCII 字符";
        bool ok=false;
        qSave.call([&]{ok=writeImage(GatewayPath,*tmp);});
        if(!ok)return "无法写入网关设置";
        delete gateway;gateway=tmp.release();
    }
    ++gatewayRevision;
    return nullptr;
}
}
