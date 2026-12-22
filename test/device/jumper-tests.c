/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#include "unity.h"
#include "loopback-tests.h"
#include "device-tests.h"

int runTests(void) {
    UNITY_BEGIN();
    runLoopbackTests();
    return UNITY_END();
}
