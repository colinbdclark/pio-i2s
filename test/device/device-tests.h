/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#ifndef TEST_DEVICE_TESTS_H
#define TEST_DEVICE_TESTS_H

#ifdef __cplusplus
extern "C" {
#endif

int runTests(void);

void beginTestWatchdog(void);

void endTestWatchdog(void);

#ifdef __cplusplus
}
#endif

#endif // TEST_DEVICE_TESTS_H
