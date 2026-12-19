#pragma once

#include <ESPAsyncWebServer.h>

#include <vector>

#include "can.hpp"

void init_api(AsyncWebServer& server, AsyncWebSocket& ws, const std::vector<CANManager*>& buses);

void update_api();
