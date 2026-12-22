/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "pico-fault-reporting.hpp"
#include "pico-test-runner.hpp"
#include "device-tests.h"

void beginTestWatchdog(void) {
    OnDeviceTesting::beginTest();
}

void endTestWatchdog(void) {
    OnDeviceTesting::endTest();
}

int main() {
    set_sys_clock_khz(153600, true);
    stdio_init_all();
    OnDeviceTesting::installFaultReporting();
    OnDeviceTesting::runPicoTests(runTests);
}
