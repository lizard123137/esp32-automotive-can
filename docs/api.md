# API reference

The firmware has three interfaces:

| Interface | Transport | Used for |
| --- | --- | --- |
| [HTTP REST API](#http-rest-api) | HTTP/1.1 on port 80 | Serving the dashboard, reading frames and the scheduler, changing one signal |
| [WebSocket protocol](#websocket-protocol) | `ws://<host>/ws` | Live state and frame streaming, batched signal updates |
| [C++ firmware API](#c-firmware-api) | Source code | Defining devices, messages and signals |

All routes are registered in `init_api()` in `src/http/api.cpp`.

## Conventions

- Signals are addressed by name, for example `speed-value`, `blinker-left` or `ignition-state`. `GET /api/scheduler` lists all names, and the [signal reference](F30-can-ids.md#signal-reference) describes the F30 signals.
- Values are engineering values (`double`). [Frame encoding](architecture.md#frame-encoding) shows how they are turned into raw bits.
- CAN IDs are decimal JSON numbers, so `417` is `0x1A1`.
- Byte arrays are JSON arrays of numbers from 0 to 255.
- There is no authentication and no CORS header. The API is meant for a trusted local network and for the dashboard, which is served from the same origin.

## HTTP REST API

| Method | Path | Description |
| --- | --- | --- |
| `GET` | [`/`](#get) | Tool selection page (HTML) |
| `GET` | [`/cluster`](#get-cluster) | F30 cluster dashboard (HTML) |
| `GET` | [`/obd2`](#get-obd2) | OBD2 diagnostic trouble codes (HTML) |
| `GET` | [`/monitor`](#get-monitor) | CAN monitor (HTML) |
| `GET` | [`/api/read`](#get-apiread) | Received CAN frames, optionally per bus |
| `GET` | [`/api/scheduler`](#get-apischeduler) | Timers, messages, signals and their current values |
| `PATCH` | [`/api/signals/{name}`](#patch-apisignalsname) | Set one signal value |
| `GET` | [`/api/obd2`](#get-apiobd2) | Diagnostic trouble codes gathered by the OBD2 client |
| `POST` | [`/api/obd2/bus/{name}`](#post-apiobd2busname) | Switch the bus the OBD2 client polls |

Any other path or method returns 404.

The firmware supports several CAN buses at once (see [Multiple buses](#multiple-buses)). The web pages are four separate HTML documents, each stored in flash as a `PROGMEM` string in `include/http/generated/html_*.hpp`, generated from `web/*.html` by `scripts/gen_pages.py`.

### `GET /`

The tool selection page: links to the cluster dashboard, the CAN monitor and the OBD2 reader.

### `GET /cluster`

The F30 cluster dashboard: signal controls and live TX payloads. Its cards and telemetry drawer are described in [Setup and usage](setup.md#3-using-the-web-dashboard).

### `GET /obd2`

The OBD2 reader: stored, pending and permanent trouble codes, with a bus selector in the header.

### `GET /monitor`

The CAN monitor: the per-bus received-frames table with a bus selector, plus the TX schedule.

| | |
| --- | --- |
| Response (all four) | `200 OK`, `Content-Type: text/html` |

### `GET /api/read`

Returns the most recently received CAN frames of one bus, oldest first, at most 250 (`CANManager::MAX_HISTORY_SIZE`). The data comes from a per-bus snapshot that `update_api()` refreshes every 250 ms, so it can be up to 250 ms old.

| | |
| --- | --- |
| Parameters | `bus` (optional): name of the bus to read, as registered in `init_api()`. Without it the first bus is returned. An unknown name returns `404`. |
| Response | `200 OK`, `Content-Type: application/json` |

=== "Request"

    ```bash
    curl "http://f30.local/api/read?bus=car"
    ```

=== "Response"

    ```json
    {
      "type": "frames",
      "bus": "car",
      "frames": [
        { "id": 435, "dlc": 8, "data": [252, 246, 1, 246, 86, 255, 130, 121] },
        { "id": 709, "dlc": 7, "data": [71, 242, 0, 16, 63, 112, 220] }
      ]
    }
    ```

    These are frames `0x1B3` and `0x2C5`, which the cluster sends by itself (see [Packets sent by the cluster](F30-cluster.md#packets-sent-by-the-cluster)).

| Field | Type | Description |
| --- | --- | --- |
| `type` | string | Always `"frames"`. The WebSocket uses the same document. |
| `bus` | string | Name of the bus the frames came from |
| `frames[].id` | number | Identifier as reported by `mcp_can`. Bit 31 (`0x80000000`) is set for 29-bit extended frames and bit 30 (`0x40000000`) for remote frames. |
| `frames[].dlc` | number | Data length code (0 to 8) |
| `frames[].data` | number[] | `dlc` payload bytes |

### `GET /api/scheduler`

Returns the whole active scheduler: every timer with its messages, and every message with its signals and their current values. The dashboard uses it to find out which signals exist and how they are encoded.

| | |
| --- | --- |
| Parameters | none |
| Response | `200 OK`, `Content-Type: application/json` |

=== "Request"

    ```bash
    curl http://f30.local/api/scheduler
    ```

=== "Response (first timer only)"

    ```json
    {
      "timers": [
        {
          "interval": 20,
          "messages": [
            {
              "id": 417,
              "name": "Speed",
              "counter": 7,
              "dlc": 4,
              "default_payload": [192, 0, 0, 129, 0, 0, 0, 0],
              "signals": [
                { "name": "speed-value", "start_bit": 8, "bit_length": 24, "factor": 1, "offset": 0, "value": 8454144 }
              ]
            },
            {
              "id": 243,
              "name": "RPM",
              "counter": 7,
              "dlc": 7,
              "default_payload": [96, 0, 192, 240, 0, 255, 255, 0],
              "signals": [
                { "name": "rpm-value", "start_bit": 8, "bit_length": 8, "factor": 1, "offset": 0, "value": 0 },
                { "name": "rpm-calculated-gear", "start_bit": 32, "bit_length": 8, "factor": 1, "offset": 0, "value": 0 }
              ]
            }
          ]
        }
      ]
    }
    ```

    The real response goes on with the 100 ms timer (15 messages) and the 500 ms timer (4 messages).

| Field | Type | Description |
| --- | --- | --- |
| `timers[].interval` | number | Timer period in ms |
| `messages[].id` | number | CAN ID (decimal) |
| `messages[].name` | string | Readable message name |
| `messages[].counter` | number | Current value of the message's rolling counter, or `-1` if it has none |
| `messages[].dlc` | number | Payload length before the CRC byte. With a CRC, the frame on the bus is `dlc + 1` bytes. |
| `messages[].default_payload` | number[8] | Template payload. Always 8 entries, only the first `dlc` are used. |
| `signals[].name` | string | Name used by `PATCH` and the WebSocket |
| `signals[].start_bit`, `bit_length` | number | Bit position within the payload, and width |
| `signals[].factor`, `offset` | number | Scaling between the value and the raw bits |
| `signals[].value` | number | Current engineering value |

### `PATCH /api/signals/{name}`

Sets one signal value. The route is the regular expression `^\/api\/signals\/([\w-]+)$`, which needs the `-DASYNCWEBSERVER_REGEX` build flag. `{name}` can therefore contain letters, digits, `_` and `-`.

The value is taken from the first of these sources that is present:

| Priority | Source | Example |
| --- | --- | --- |
| 1 | Query parameter `value` | `PATCH /api/signals/ignition-state?value=138` |
| 2 | Form field `value` (`application/x-www-form-urlencoded`) | body `value=138` |
| 3 | JSON object with a numeric `value` | body `{"value": 138}` |
| 4 | Bare JSON number | body `138` |

A value from the query string or a form must parse completely as a finite number. A JSON value must be a number. Bodies larger than 256 bytes are ignored, which results in a `400`.

| Status | Body | When |
| --- | --- | --- |
| `200 OK` | `{"status":"success"}` | The value was applied. A `state` message is also broadcast to every WebSocket client. |
| `400 Bad Request` | `{"status":"error","message":"Missing or invalid 'value' parameter"}` | No value found, or it is not a valid number |
| `404 Not Found` | `{"status":"error","message":"Signal not found"}` | No signal with that name in the active scheduler |

=== "Query parameter"

    ```bash
    # Ignition ON (0x8A = 138)
    curl -X PATCH "http://f30.local/api/signals/ignition-state?value=138"
    ```

=== "Form body"

    ```bash
    # Left indicator on
    curl -X PATCH -d "value=1" http://f30.local/api/signals/blinker-left
    ```

=== "JSON body"

    ```bash
    # 50 km/h as encoded by the dashboard: (0x91 << 16) | trunc(50 * 64.01)
    curl -X PATCH -H "Content-Type: application/json" \
         -d '{"value": 9505920}' http://f30.local/api/signals/speed-value
    ```

=== "Responses"

    ```json
    {"status":"success"}
    ```

    ```json
    {"status":"error","message":"Signal not found"}
    ```

### `GET /api/obd2`

Returns the diagnostic trouble codes gathered by the OBD2 client (see [OBD-II](OBD2-overview.md)). The client polls modes `$03` (stored), `$07` (pending) and `$0A` (permanent) on `0x7DF` and reassembles the ISO-TP answers of every ECU.

| | |
| --- | --- |
| Parameters | none |
| Response | `200 OK`, `Content-Type: application/json` |

=== "Request"

    ```bash
    curl http://f30.local/api/obd2
    ```

=== "Response"

    ```json
    {
      "polling": false,
      "bus": "car",
      "buses": ["main", "car"],
      "stored": ["P0133"],
      "pending": [],
      "permanent": []
    }
    ```

| Field | Type | Description |
| --- | --- | --- |
| `polling` | boolean | `true` while a request is waiting for an ECU answer |
| `bus` | string | Name of the bus the client currently polls, or `""` if it is not on a registered bus |
| `buses` | string[] | All bus names the client can be switched to |
| `stored`, `pending`, `permanent` | string[] | Decoded trouble codes, e.g. `"P0133"` |

### `POST /api/obd2/bus/{name}`

Switches the bus the OBD2 client polls. `{name}` must be one of the buses registered in `init_api()`.

| Status | Body | When |
| --- | --- | --- |
| `200 OK` | `{"status":"success","bus":"car"}` | The client now polls the named bus |
| `404 Not Found` | `{"status":"error","message":"Unknown bus"}` | No bus with that name |

=== "Request"

    ```bash
    curl -X POST http://f30.local/api/obd2/bus/car
    ```

## WebSocket protocol

Connect to `ws://<host>/ws`, for example `ws://f30.local/ws`. All messages are JSON text frames.

### Connection lifecycle

```mermaid
sequenceDiagram
    participant C as Client
    participant S as ESP32 (/ws)

    C->>S: WebSocket handshake
    S-->>C: state
    S-->>C: frames (one message per bus)
    loop while connected
        S-->>C: state (every 1000 ms)
        S-->>C: frames (every 250 ms per bus, only if new frames arrived)
    end
    C->>S: set (values)
    S-->>C: state (to all clients, immediately)
    C->>S: sync
    S-->>C: state + frames (to this client only)
```

### Client to server

| Message | Format | Effect |
| --- | --- | --- |
| Batch update | `{"type":"set","values":{"<name>":<number>, ...}}` | Applies every entry and broadcasts one `state` message |
| Single update | `{"signal":"<name>","value":<number>}` | Handled as a batch of one |
| Resync | `{"type":"sync"}` | The server replies to this client with `state` and `frames` |

```json
{"type":"set","values":{"blinker-left":1,"blinker-right":1}}
```

```json
{"signal":"ignition-state","value":138}
```

```json
{"type":"sync"}
```

How the server handles incoming messages:

- Only complete, unfragmented text frames are processed.
- Malformed JSON is silently ignored.
- Values must be JSON numbers or booleans (`true` is 1, `false` is 0). Strings and other types are skipped.
- Unknown signal names are skipped. The server sends no error and no acknowledgement.
- If at least one value was applied, a `state` message goes to all clients, the sender included. If nothing was applied, nothing is sent.
- `type` is only checked for `"sync"`. Any other message with a `values` object, or with `signal` and `value` fields, is treated as an update.

### Server to client: `state`

The device status, all signal values and the current encoded payload of every scheduled message:

```json
{
  "type": "state",
  "uptime": 734512,
  "heap": 203412,
  "clients": 1,
  "can": true,
  "buses": { "main": true, "car": false },
  "net": { "mode": "STA", "ip": "192.168.18.15", "rssi": -58 },
  "signals": {
    "speed-value": 9505920,
    "rpm-value": 19,
    "rpm-calculated-gear": 0,
    "ignition-state": 138
  },
  "tx": [
    { "id": 417, "crc": true, "data": [197, 128, 12, 145] },
    { "id": 243, "crc": true, "data": [101, 19, 192, 240, 0, 255, 255] }
  ]
}
```

The example is shortened. The real message lists all 21 signals and has one `tx` entry for each of the 21 messages.

| Field | Type | Description |
| --- | --- | --- |
| `type` | string | `"state"` |
| `can` | boolean | `true` once the first bus's MCP2515 has been initialised. Kept for pages that show a single indicator. |
| `buses` | object | `{ "<name>": ready }` for every registered bus; the pages with a bus selector use this |
| `uptime` | number | Milliseconds since boot (`millis()`) |
| `heap` | number | Free heap in bytes (`ESP.getFreeHeap()`) |
| `clients` | number | Connected WebSocket clients |
| `net.mode` | string | `"STA"` when connected to a Wi-Fi network, otherwise `"AP"` |
| `net.ip` | string | Station IP, or the access point IP (`192.168.4.1`) in AP mode |
| `net.rssi` | number | Signal strength in dBm, STA mode only |
| `signals` | object | `{ "<name>": value }` for every signal of the active scheduler |
| `tx[].id` | number | CAN ID of a scheduled message, in scheduler order |
| `tx[].crc` | boolean | `true` if the message has a `crc_func`, so encoding adds a CRC byte on the bus |
| `tx[].data` | number[] | The first `dlc` bytes from `getBytes()`: the payload with the counter's current value and without the CRC byte |

### Server to client: `frames`

The same document as [`GET /api/read`](#get-apiread), sent once per bus: `{"type":"frames","bus":"main","frames":[{"id","dlc","data"}, ...]}`.

### Timing

| Message | Trigger | Recipients |
| --- | --- | --- |
| `state` | Connect, `sync` | Requesting client |
| `state` | Every 1000 ms, and right after every accepted change (WebSocket `set` or HTTP `PATCH`) | All clients |
| `frames` | Connect, `sync` | Requesting client |
| `frames` | Every 250 ms per bus, if that bus' RX history changed | All clients |

Periodic broadcasts only go out while at least one client is connected. Once per second the server also calls `cleanupClients()`, which closes the oldest connections above the library's client limit.

### Example client

```js
const ws = new WebSocket('ws://f30.local/ws');

ws.onopen = () => {
  // Ignition ON and hazard lights in one batch
  ws.send(JSON.stringify({
    type: 'set',
    values: { 'ignition-state': 0x8A, 'blinker-left': 1, 'blinker-right': 1 },
  }));
};

ws.onmessage = event => {
  const msg = JSON.parse(event.data);
  if (msg.type === 'state') console.log('uptime', msg.uptime, 'speed', msg.signals['speed-value']);
  if (msg.type === 'frames') console.log(msg.frames.length, 'frames buffered');
};
```

### How the dashboard uses the protocol

- Changes made at the same moment are batched into one `set` message, sent at most every 40 ms.
- For 450 ms after the user changes a signal, incoming `state` values for that signal are ignored, so a slider doesn't jump back while it is being dragged.
- If nothing arrives for 4 s, the socket is treated as dead. Reconnect attempts back off exponentially from 0.5 s up to 8 s.
- While the WebSocket is down, the page polls `GET /api/scheduler` and `GET /api/read` every 1.5 s and sends changes as `PATCH` requests, at most every 120 ms.
- When the tab becomes visible again, the page sends `sync`, or reconnects straight away.

## C++ firmware API

How these classes work together at runtime is described in [System architecture](architecture.md).

### Global objects

Defined in `src/main.cpp`:

```cpp
// One bus in the default configuration. Every physical bus needs one
// CANInterface (here an Mcp2515Interface) and one CANManager; see below.
static constexpr uint8_t CAN_CS_PIN = 3;
static Mcp2515Interface main_interface(CAN_CS_PIN, MCP_ANY, CAN_500KBPS, MCP_8MHZ);
static CANManager main_manager(main_interface, "main");

Scheduler current_scheduler(&main_interface);   // extern in scheduler.hpp
Obd2Client obd2_client(&main_interface);        // extern in obd2.hpp

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");
```

### Multiple buses

The firmware is bus-agnostic: everything that reads or writes frames goes through the abstract `CANInterface`, and the API works on a list of `CANManager` instances — one entry per physical bus. `init_api()` receives that list, and the web pages and `/api/read?bus=...` select from it. The default configuration registers a single bus named `main`; more can be added without touching the scheduler, devices or API code.

Adding another bus is one `CANInterface` + one `CANManager` + one entry in the bus table. For example, in `src/main.cpp`:

```cpp
static constexpr uint8_t AUX_CS_PIN = 4;   // example: a second MCP2515 on another CS pin
static Mcp2515Interface car_interface(AUX_CS_PIN, MCP_ANY, CAN_500KBPS, MCP_8MHZ);
static CANManager car_manager(car_interface, "car");

static Bus buses[] = {
    { &main_interface, &main_manager },
    { &car_interface, &car_manager },      // register it alongside the first bus
};
```

and pass `{ &main_manager, &car_manager }` to `init_api()`. Schedulers, input devices and the OBD2 client can each be bound to whichever bus they belong on.

A missing MCP2515 is not fatal: `setup()` tries `init()` three times per bus, and `loop()` retries every 5 s while the interface is down. Frames are only read and written while `ready()` is true, because an uninitialised MCP2515 returns garbage over SPI.

### `DBCSignal`

`include/dbc/dbc_signal.hpp` describes one bit field of a message, modelled on a `.dbc` `SG_` line (see [DBC files](DBC-overview.md)).

```cpp
struct DBCSignal {
    std::string name;       // API name, e.g. "speed-value"
    uint8_t start_bit;      // first bit, counted LSB-first from payload byte 0
    uint8_t bit_length;     // 1..64
    double factor;          // raw = (value - offset) / factor
    double offset;
    double value;           // current engineering value
    bool is_signed;         // not used by the encoder yet
    bool is_little_endian;  // not used by the encoder yet
};
```

### `DBCMessage`

`include/dbc/dbc_message.hpp` describes one CAN message, modelled on a `.dbc` `BO_` line.

```cpp
class DBCMessage {
public:
    std::string name;
    uint32_t id;                                   // 11-bit standard identifier
    uint8_t dlc;                                   // payload bytes, excluding the CRC byte
    std::array<uint8_t, 8> default_payload{};      // template; signals and counter are written over it
    std::vector<DBCSignal*> signals;               // borrowed pointers into the scheduler's signal map
    std::function<uint8_t(const uint8_t*, size_t, uint8_t)> crc_func = nullptr;
    uint8_t final_xor = 0;                         // passed to crc_func
    Counter *counter;                              // optional rolling counter
    uint8_t counter_start_bit = 0;

    DBCMessage(std::string name, uint32_t id, uint8_t dlc, Counter *counter = nullptr);

    std::array<uint8_t, 8> getBytes() const;             // payload with signals and counter applied
    uint8_t encode(std::array<uint8_t, 8>& out) const;   // getBytes() + optional CRC into out; returns the frame length
};
```

`DBCMessage` does not send by itself. `Scheduler::send()` (private) encodes a message with `encode()` and writes the frame to the bus the scheduler is bound to via `CANInterface::write_frame()`.

### `Counter`

`include/counter.hpp` is a wrapping rolling counter.

```cpp
class Counter {
public:
    uint8_t value, min_value, max_value, bit_length, step;

    Counter(uint8_t min_value, uint8_t max_value, size_t bit_length, uint8_t increment = 1);
    void increment();   // value = min + ((value - min + step) % (max - min + 1))
};
```

### `Timer`

`include/timer.hpp` and `src/timer.cpp` group the messages that are sent with the same period.

```cpp
class Timer {
public:
    uint64_t interval;                    // ms
    std::vector<DBCMessage*> messages;
    std::vector<Counter*> counters;       // incremented after each transmission round

    Timer(uint64_t interval);

    bool due() const;     // wrap-safe: millis() - last_timestamp >= interval
    void advance();       // increments the counters, then restarts the period
};
```

The timer itself does not send: `Scheduler::step()` checks `due()` on every timer, sends each of its messages, and then calls `advance()`.

### `Scheduler`

`include/scheduler.hpp` and `src/scheduler.cpp` own the timers, counters, messages and signals of one device, and send everything on the `CANInterface` they are bound to. One scheduler per (device, bus) pair.

```cpp
class Scheduler {
public:
    explicit Scheduler(CANInterface* bus = nullptr);

    // Builder API: each function creates an object that the scheduler owns
    // (via unique_ptr) and returns a borrowed raw pointer, or nullptr if the
    // name/timer/message is unknown or already taken.
    Timer* add_timer(const std::string& name, uint64_t interval);
    Counter* add_counter(const std::string& timer_name, const std::string& name,
                         uint8_t min, uint8_t max, size_t length, uint8_t inc);
    DBCMessage* add_message(const std::string& timer_name, const std::string& name,
                            uint32_t id, uint8_t dlc);
    DBCSignal* add_signal(const std::string& message_name, const DBCSignal& definition);

    void step();                                                   // Timer::due() on every timer: send due messages, then advance counters
    int updateSignalValue(const std::string& signal_name, double value);  // hash-map lookup; 0 = updated, -1 = not found

    const std::unordered_map<std::string, std::unique_ptr<Timer>>& timers() const;
    const std::unordered_map<std::string, std::unique_ptr<Counter>>& counters() const;
    const std::unordered_map<std::string, std::unique_ptr<DBCMessage>>& messages() const;
    const std::unordered_map<std::string, std::unique_ptr<DBCSignal>>& signals() const;
};

extern Scheduler current_scheduler;
```

The scheduler lives on the loop task while the HTTP/WebSocket handlers run on the AsyncTCP task, so the API layer does not touch scheduler internals directly: `signal_values()` returns a snapshot of the current signal values for the handlers to serialise (see [Concurrency](architecture.md#two-freertos-tasks-share-state)). If the scheduler's bus is null or not `ready()`, `step()` returns without ticking anything.

### `CANInterface` and `CANManager`

`include/can_interface.hpp` separates the transport from everything else: messages, schedulers and devices only see the abstract `CANInterface`, so the CAN chip can be swapped without touching them.

```cpp
struct CANFrame {
    uint32_t id;                    // mcp_can ID incl. extended (0x80000000) / RTR (0x40000000) flags
    uint8_t dlc;
    std::array<uint8_t, 8> data;
};

class CANInterface {
public:
    virtual bool init() = 0;                                        // bring the controller up, safe to retry
    virtual bool ready() const = 0;                                 // frames are only read/written when true
    virtual bool read_frame(CANFrame& frame) = 0;                   // false if no frame is available
    virtual bool write_frame(uint32_t id, uint8_t dlc, const uint8_t* data) = 0;
};

class Mcp2515Interface : public CANInterface {
public:
    Mcp2515Interface(uint8_t cs_pin, uint8_t id_mode, uint8_t speed, uint8_t clock);
    // init() runs can_device.begin() and switches to MCP_NORMAL; write_frame()
    // calls sendMsgBuf() under the hood.
};
```

`include/can.hpp` holds the receive side. CS pins are plain constants next to the interface definitions in `src/main.cpp` (`CAN_CS_PIN` = 3 for the default bus):

```cpp
class CANManager {
public:
    RingBuffer<CANFrame, MAX_HISTORY_SIZE> history;  // oldest first, forward-iterable
    static constexpr size_t MAX_HISTORY_SIZE = 250;

    explicit CANManager(CANInterface& bus, const char* name = "");
    CANInterface& interface() const;   // the bus this manager reads from
    const char* name() const;          // bus identifier used by the HTTP API and logs
    void set_callback(std::function<void(const CANFrame&)> callback);  // e.g. the OBD2 client
    bool readFrame();   // if a frame is available: read one, append, drop the oldest when full, then call the callback
};
```

### `getCrc8`

`include/crc/crc.hpp` implements the table-driven SAE J1850 CRC-8 described under [Checksum](F30-cluster.md#checksum).

```cpp
inline uint8_t getCrc8(const uint8_t message[], size_t n_bytes, uint8_t final_xor);
// returns crc ^ final_xor
```

### `init_api` and `update_api`

`include/http/api.hpp`:

```cpp
// Buses are CANManager instances; the bus identifier is CANManager::name()
// (used by /api/read?bus=... and the OBD2 selector). Index 0 is the default.

void init_api(AsyncWebServer& server, AsyncWebSocket& ws, const std::vector<CANManager*>& buses);
void update_api();             // call from loop()
```

`init_api()` registers the HTTP routes and `/ws`, and stores the bus list. `update_api()` refreshes the per-bus frame snapshots and publishes `frames` and `state` as listed under [Timing](#timing).

### Device profiles

`include/devices.hpp`:

```cpp
// Device scheduler builders: fill the given scheduler (already bound to a bus)
// with the timers, messages and signals of the device.
void init_scheduler_f30_cluster(Scheduler& scheduler);   // BMW F30 instrument cluster (src/devices/output/f30_cluster.cpp)

// Input devices: bring up their peripherals and consume frames received from a bus.
bool yaris_gr2_init_display();              // SSD1306 display (src/devices/input/yaris_gr2.cpp)
void yaris_gr2_on_frame(const CANFrame& frame);
```

`setup()` creates the scheduler bound to a bus and fills it: `init_scheduler_f30_cluster(current_scheduler);`. Custom ID/signal mappings shared between devices live in `src/devices/mappings/`.

### OBD2 client

`include/obd2.hpp` and `src/obd2.cpp` implement an OBD2 poller that runs on one bus (see [OBD-II](OBD2-overview.md)):

```cpp
class Obd2Client {
public:
    explicit Obd2Client(CANInterface* bus = nullptr);
    void set_bus(CANInterface* bus);        // switch buses, also reachable via POST /api/obd2/bus/{name}
    CANInterface* bus() const;
    void on_frame(const CANFrame& frame);   // feed every received frame from any bus; ISO-TP reassembly filters by ID
    void update();                          // call from loop(): polls modes 03/07/0A on 0x7DF every 5 s
    bool busy() const;
    const std::vector<Obd2Dtc> stored() const;      // copies; safe to read from the web task
    const std::vector<Obd2Dtc> pending() const;
    const std::vector<Obd2Dtc> permanent() const;
};

extern Obd2Client obd2_client;
```

The client's state is shared between tasks: `on_frame()` fires from the loop task (via the `CANManager` callback) while the HTTP/WebSocket handlers read the results on the AsyncTCP task. The DTC lists are therefore guarded by a mutex, and `stored()`, `pending()` and `permanent()` return copies, so reading them from a handler is safe while `update()` and `on_frame()` run.

### `Logger`

`include/logger.hpp`:

```cpp
enum logger_level { ERROR, INFO, DEBUG };
Logger::print(INFO, "CAN", "Initialized CAN");   // printf-style; messages above current_level (INFO) are dropped
```

### Adding a new device

Pull requests are welcome, especially ones that add support for new devices. To add a device:

1. Create a file named after it under `src/devices/` (e.g. `src/devices/output/` for dashboards the firmware drives, `src/devices/input/` for devices it reads).
2. Declare its builder in `include/devices.hpp`: `void init_scheduler_<device>(Scheduler& scheduler);`
3. Fill the scheduler in that function with the builder API. The scheduler is already bound to a bus by the caller.

`src/devices/output/f30_cluster.cpp` is a complete working example.

The example below adds a made-up 4-byte message `0x123`; it is not a real F30 message. It has one scaled temperature signal, a shared 4-bit counter and a CRC, and is sent every 100 ms:

```cpp title="src/devices/output/f30_cluster.cpp"
// 1. Signal definition: payload byte 1, 0.5 °C per bit, offset -40 °C
//    25.0 °C -> raw = (25.0 - (-40.0)) / 0.5 = 130 = 0x82
//    Plain configuration data; add_signal() copies it into the scheduler.
static DBCSignal dbc_sig_example_temp = {
    .name = "example-temp",     // the name used by PATCH and the WebSocket
    .start_bit = 8,
    .bit_length = 8,
    .factor = 0.5,
    .offset = -40.0,
    .value = 25.0,
};

void init_scheduler_example(Scheduler& scheduler) {
    // 2. Timer (every 100 ms) and the shared counter it increments
    Timer* timer_mid = scheduler.add_timer("mid", 100);
    Counter* counter_4bit = scheduler.add_counter("mid", "counter_4bit", 0, 14, 4, 1);

    // 3. Message: 4 payload bytes + 1 CRC byte = 5-byte frame on the bus
    DBCMessage* msg = scheduler.add_message("mid", "Example Status", 0x123, 4);
    msg->default_payload = { 0xF0, 0x00, 0xFF, 0xFF };
    msg->counter = counter_4bit;          // low nibble of payload byte 0
    msg->crc_func = getCrc8;              // CRC becomes byte 0 on the bus
    msg->final_xor = 0x00;                // real BMW IDs need their own constant

    // 4. Attach the signal
    scheduler.add_signal("Example Status", dbc_sig_example_temp);
}
```

In `setup()`:

```cpp
Scheduler example_scheduler(&main_interface);   // or whichever bus the device sits on
init_scheduler_example(example_scheduler);
```

After flashing, the message shows up in the dashboard's **Transmitted** table, and you can control the signal straight away without changing `api.cpp`:

```bash
curl -X PATCH "http://f30.local/api/signals/example-temp?value=90"
```

Things to keep in mind:

- With a CRC, `dlc` can be at most 7, because the CRC byte takes one of the 8 bytes of a classic CAN frame.
- `add_signal()` copies the signal definition into the scheduler and returns a pointer to that copy. Runtime updates change the copy, not the static object; `message->signals` holds borrowed pointers to those copies.
- Every builder function returns `nullptr` when the name is taken or the referenced timer/message is unknown; check the return value during development.
- Signal names must be unique across the scheduler, because `updateSignalValue()` does a hash-map lookup by name. Use only letters, digits, `_` and `-`, so that the `PATCH` route matches the name.
- A counter only advances if it is registered with a timer through `add_counter()`; see [Scheduling and timing](architecture.md#scheduling-and-timing).
