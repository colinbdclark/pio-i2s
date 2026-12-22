/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#include "pico/stdio.h"
#include "device-tests.h"
#include "test-support.h"

void setUp(void) {
    stdio_flush();
    beginTestWatchdog();
}

void tearDown(void) {
    testRunCleanups();
    endTestWatchdog();
    stdio_flush();
}
