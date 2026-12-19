#pragma once

/**
 *
 * This file contains function prototypes for creating device schedulers.
 * A device scheduler is used for communicating with an automotive peripheral.
 *
 * To add support for a new device you will need to know the CAN messages it receives.
 *
 * In the future the goal will be to create a GUI for creating schedulers dynamically,
 * but for now this will be more than enough to showcase interacting with devices.
 *
 */

#include "can.hpp"
#include "scheduler.hpp"

// Device scheduler builders: fill the given scheduler (already bound to a bus) with
// the timers, messages and signals of the device.
void init_scheduler_f30_cluster(Scheduler& scheduler);

// Input devices: bring up their peripherals and consume frames received from a bus.
bool yaris_gr2_init_display();
void yaris_gr2_on_frame(const CANFrame& frame);
