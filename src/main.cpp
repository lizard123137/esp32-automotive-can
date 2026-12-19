#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include <vector>

#include "can.hpp"
#include "can_interface.hpp"
#include "devices.hpp"
#include "http/api.hpp"
#include "logger.hpp"
#include "obd2.hpp"
#include "scheduler.hpp"
#include "secrets.hpp"

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

// One MCP2515 bus for reading frames (exposed via the HTTP/WebSocket API).
// A missing MCP2515 is not fatal: init is retried every CAN_RETRY_INTERVAL_MS.
static constexpr uint8_t CAN_CS_PIN = 3;
static Mcp2515Interface main_interface(CAN_CS_PIN, MCP_ANY, CAN_500KBPS, MCP_8MHZ);

static CANManager main_manager(main_interface, "main");

Scheduler current_scheduler(&main_interface);
// Declared extern in obd2.hpp so the HTTP layer can read it
Obd2Client obd2_client(&main_interface);

// If the network from secrets.hpp can't be joined, the ESP32 opens its own access point instead.
static constexpr unsigned long WIFI_CONNECT_TIMEOUT_MS = 8000;
static constexpr const char *MDNS_HOSTNAME = "f30";
static constexpr const char *FALLBACK_AP_SSID = "BMW_F30_Cluster";
static constexpr const char *FALLBACK_AP_PASS = "12345678";

// CAN init must not block boot: without a responding MCP2515 WiFi and the web UI still have to come up.
static constexpr int CAN_INIT_ATTEMPTS = 3;
static constexpr unsigned long CAN_RETRY_INTERVAL_MS = 5000;

struct Bus {
    CANInterface* interface;
    CANManager* manager;
    unsigned long last_init_attempt = 0;
};

static Bus buses[] = {
    { &main_interface, &main_manager },
};

void setup() {
    Serial.begin(9600);
    Logger::print(INFO, "UART", "Started serial communication");

    //
    // WiFi Setup
    //

    // Connect to WiFi that was set in secrets.hpp (template: secrets.example.hpp)
    WiFi.setHostname(MDNS_HOSTNAME);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    if (WiFi.waitForConnectResult(WIFI_CONNECT_TIMEOUT_MS) == WL_CONNECTED) {
        Logger::print(INFO, "WiFi", "WiFi connected, IP: %s", WiFi.localIP().toString().c_str());

        if (MDNS.begin(MDNS_HOSTNAME)) {
            MDNS.addService("http", "tcp", 80);
            Logger::print(INFO, "mDNS", "Dashboard available at http://%s.local", MDNS_HOSTNAME);
        } else {
            Logger::print(ERROR, "mDNS", "Failed to start mDNS responder");
        }
    } else {
        Logger::print(ERROR, "WiFi", "Failed to connect to wifi SSID: %s, starting access point %s", WIFI_SSID, FALLBACK_AP_SSID);

        // Stop the station's reconnect attempts, their channel scans would disrupt clients of the fallback AP
        WiFi.disconnect();
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP(FALLBACK_AP_SSID, FALLBACK_AP_PASS);
        Logger::print(INFO, "WiFi", "Access point IP: %s", WiFi.softAPIP().toString().c_str());
    }

    //
    // CAN Setup
    //

    for (Bus& bus : buses) {
        bool ready = false;
        for (int attempt = 0; attempt < CAN_INIT_ATTEMPTS && !ready; ++attempt) {
            ready = bus.interface->init();
            if (!ready) {
                delay(500);
            }
        }
        bus.last_init_attempt = millis();

        if (ready) {
            Logger::print(INFO, "CAN", "Initialized CAN bus '%s'", bus.manager->name());
        } else {
            Logger::print(ERROR, "CAN", "MCP2515 for bus '%s' not responding, continuing without it (retrying every %lu ms)", bus.manager->name(), CAN_RETRY_INTERVAL_MS);
        }
    }

    //
    // HTTP Setup
    //
    init_api(server, ws, { &main_manager });

    //
    // OBD2 Setup: frames are forwarded to the client, which filters by CAN-ID range
    // Input devices: every received frame is forwarded to the Yaris GR display
    //
    main_manager.set_callback([](const CANFrame& frame) {
        obd2_client.on_frame(frame);
        yaris_gr2_on_frame(frame);
    });

    //
    // Initialize device scheduler
    //
    init_scheduler_f30_cluster(current_scheduler);
    yaris_gr2_init_display();
}

void loop() {
    for (Bus& bus : buses) {
        // Without a responding MCP2515 the SPI reads are garbage (DLC up to 15), so skip all CAN traffic until init succeeds.
        if (bus.interface->ready()) {
            bus.manager->readFrame();
        } else if (millis() - bus.last_init_attempt >= CAN_RETRY_INTERVAL_MS) {
            bus.last_init_attempt = millis();
            if (bus.interface->init()) {
                Logger::print(INFO, "CAN", "Initialized CAN bus '%s'", bus.manager->name());
            }
        }
    }

    //current_scheduler.step();
    obd2_client.update();

    update_api();
}
