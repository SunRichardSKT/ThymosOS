// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <ArduinoJson.h>
namespace Modules {
void shutdown();
void tick(bool paused,uint8_t mood);
void status(JsonObject out);
const char* command(JsonVariantConst input,bool paused);
uint8_t* copyMedia(size_t& size,const char*& type);
}
