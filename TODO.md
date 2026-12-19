# esp32-automotive-can

### Reading from CAN bus
- [x] Reading packets from automotive canbus
- [ ] Reading OBD errors
- [ ] Maybe use INT pin of MCP2515 to inform program about receiving data

### Writing to CAN bus
- [ ] Maybe parsing DBC files for data (or use a json with the same information)
- [x] Create debug logging system, with adjustable priority levels, to track data being sent
- [ ] Refactor timers to be interpreted as signals

### Mapping CAN frames
- [x] Add the ability to use multiple can bus connections
- [x] Add the ability to set callbacks to certain can frame reads
- [x] Optimize setting signal values

### F30 gauge
- [ ] Steering wheel buttons
- [x] Parking brake can message
- [ ] Fix setting gears
- [x] Fix RPM

### GUI
- [ ] Reading
    - [x] A generic table that shows the CAN frames (CAN Monitor page)
    - [x] A separate interface for reading OBD errors (OBD2 page)
    - [ ] Maybe parsing the data based on a DBC file
    - [x] Use WS for live updates about received data
- [ ] Writing
    - [x] A set of generic inputs that can be added (sliders, bytes, booleans etc) (F30 Cluster page)
    - [ ] Loading and saving the writing layout from/to a file 

### Other
- [ ] Maybe we should store the actual website in LittleFS
- [ ] Research where we can use PROGMEM to save on SRAM memory