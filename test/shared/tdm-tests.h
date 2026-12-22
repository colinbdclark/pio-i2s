/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#ifndef TEST_TDM_TESTS_H
#define TEST_TDM_TESTS_H

#include <stdint.h>
#include "unity.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "pio-i2s-tdm.h"
#include "test-support.h"

#ifdef PIOI2S_TEST_DEVICE
#include "hardware/pwm.h"
#endif

enum {
    kTDMDataOutPin = 18,
    kTDMDataInPin = 19,
    kTDMBclkPin = 16,
    kTDMNumSlots = 4,
    kTDMInterleavedBlockSize = TEST_BLOCK_SIZE * kTDMNumSlots,
    kTDMDoubleBufferSize = kTDMInterleavedBlockSize * 2,
    kTDMBitsPerFrame = kTDMNumSlots * PioI2S_TDM_BITS_PER_SLOT
};

static struct PioI2S_TDM g_tdm;
static struct PioI2S_TDM_Config g_tdmConfig;
static int32_t g_tdmOutput[kTDMDoubleBufferSize];
static int32_t g_tdmInput[kTDMDoubleBufferSize];

static struct PioI2S_TDM_Config testDefaultTDMConfig(void) {
    struct PioI2S_TDM_Config config = {
        .dataOutPin = kTDMDataOutPin,
        .dataInPin = kTDMDataInPin,
        .bclkPin = kTDMBclkPin,
        .mclkRate = 24576000,
        .sampleRate = TEST_SAMPLE_RATE,
        .numSlots = kTDMNumSlots,
        .blockSize = TEST_BLOCK_SIZE,
        .dmaIRQ = TEST_DMA_IRQ,
        .pio = TEST_PIO
    };
    return config;
}

// The library has no teardown API, so this
// mirrors the resources claimed by PioI2S_TDM_init.
static void testTDMDeinit(void) {
    PIO pio = g_tdmConfig.pio;

    irq_set_enabled(g_tdmConfig.dmaIRQ, false);
    pio_sm_set_enabled(pio, (uint) g_tdm.sm, false);
    testResetDMAChannel((uint) g_tdm.outputControlChannel);
    testResetDMAChannel((uint) g_tdm.outputDataChannel);
    testResetDMAChannel((uint) g_tdm.inputControlChannel);
    testResetDMAChannel((uint) g_tdm.inputDataChannel);
    irq_remove_handler(g_tdmConfig.dmaIRQ, g_tdm.dmaHandler);

    pio_remove_program(pio, g_tdm.program, (uint) g_tdm.programOffset);
    pio_sm_unclaim(pio, (uint) g_tdm.sm);
    dma_channel_unclaim((uint) g_tdm.outputControlChannel);
    dma_channel_unclaim((uint) g_tdm.outputDataChannel);
    dma_channel_unclaim((uint) g_tdm.inputControlChannel);
    dma_channel_unclaim((uint) g_tdm.inputDataChannel);
}

static void testTDMHandler(void) {
    PioI2S_TDM_endDMAInterruptHandler(&g_tdm);
}

static void testTDMInit(struct PioI2S_TDM_Config config) {
    g_tdmConfig = config;
    PioI2S_TDM_init(&g_tdm, &g_tdmConfig, g_tdmOutput, g_tdmInput,
        testTDMHandler);
    testRegisterCleanup(testTDMDeinit);
}

static uint32_t testDMAControlField(uint32_t control,
    uint32_t bits, uint32_t lsb) {
    return (control & bits) >> lsb;
}

static void testTDMInitConfiguresInstanceFields(void) {
    testTDMInit(testDefaultTDMConfig());

    TEST_ASSERT_EQUAL_PTR(&g_tdmConfig, g_tdm.config);
    TEST_ASSERT_EQUAL_INT(kTDMInterleavedBlockSize, g_tdm.interleavedBlockSize);
    TEST_ASSERT_EQUAL_INT(kTDMDoubleBufferSize, g_tdm.doubleBufferSize);
    TEST_ASSERT_EQUAL_PTR(&g_tdmOutput[0], g_tdm.outputBufferPointers[0]);
    TEST_ASSERT_EQUAL_PTR(&g_tdmOutput[kTDMInterleavedBlockSize],
        g_tdm.outputBufferPointers[1]);
    TEST_ASSERT_EQUAL_PTR(&g_tdmInput[0], g_tdm.inputBufferPointers[0]);
    TEST_ASSERT_EQUAL_PTR(&g_tdmInput[kTDMInterleavedBlockSize],
        g_tdm.inputBufferPointers[1]);
    TEST_ASSERT_EQUAL_UINT64(0, g_tdm.numBlocksTransferred);
    TEST_ASSERT_EQUAL_INT(TEST_DMA_IRQ - DMA_IRQ_0, g_tdm.dmaIRQIdx);

    // The DMA rings only wrap correctly if these are 8-byte aligned.
    TEST_ASSERT_EQUAL_INT(0, (int) ((uintptr_t) g_tdm.outputBufferPointers & 7u));
    TEST_ASSERT_EQUAL_INT(0, (int) ((uintptr_t) g_tdm.inputBufferPointers & 7u));
}

static void testTDMSelectsProgramForClockRatio(void) {
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();

    // The generated header gives every source file its own copy of
    // the programs, so these compare lengths instead of addresses.

    // 24576000 / (48000 * 4 * 32) = 4.
    TEST_ASSERT_EQUAL_UINT(PioI2S_TDM_div4_program.length,
        PioI2S_TDM_selectProgram(&config)->length);

    // 24576000 / (96000 * 4 * 32) = 2.
    config.sampleRate = 96000;
    TEST_ASSERT_EQUAL_UINT(PioI2S_TDM_div2_program.length,
        PioI2S_TDM_selectProgram(&config)->length);

    // 24576000 / (48000 * 8 * 32) = 2.
    config.sampleRate = 48000;
    config.numSlots = 8;
    TEST_ASSERT_EQUAL_UINT(PioI2S_TDM_div2_program.length,
        PioI2S_TDM_selectProgram(&config)->length);
}

static void testTDMInitConfiguresPIOStateMachine(void) {
    uint offset;
    pio_sm_config expected;
    pio_sm_config actual;

    testTDMInit(testDefaultTDMConfig());

    offset = (uint) g_tdm.programOffset;
    expected = pio_get_default_sm_config();
    sm_config_set_wrap(&expected, offset + PioI2S_TDM_div4_wrap_target,
        offset + PioI2S_TDM_div4_wrap);
    sm_config_set_sideset(&expected, 1, false, false);
    sm_config_set_out_pins(&expected, kTDMDataOutPin, 1);
    sm_config_set_set_pins(&expected, kTDMBclkPin + 1, 1);
    sm_config_set_sideset_pin_base(&expected, kTDMBclkPin);
    sm_config_set_in_pin_base(&expected, kTDMDataInPin);
    sm_config_set_out_shift(&expected, false, true, 32);
    sm_config_set_in_shift(&expected, false, true, 32);

    // The state machine must run undivided to follow MCLK.
    sm_config_set_clkdiv(&expected, 1.0f);

    actual = testPioGetSMConfig(g_tdmConfig.pio, (uint) g_tdm.sm);
    TEST_ASSERT_EQUAL_UINT32(expected.clkdiv, actual.clkdiv);
    TEST_ASSERT_EQUAL_UINT32(expected.execctrl, actual.execctrl);
    TEST_ASSERT_EQUAL_UINT32(expected.shiftctrl, actual.shiftctrl);
    TEST_ASSERT_EQUAL_UINT32(expected.pinctrl, actual.pinctrl);
    TEST_ASSERT_EQUAL_INT(offset + PioI2S_TDM_div4_offset_entry_point,
        pio_sm_get_pc(g_tdmConfig.pio, (uint) g_tdm.sm));
}

static void testTDMInitConfiguresOutputDMA(void) {
    PIO pio = TEST_PIO;
    dma_channel_hw_t* data;
    dma_channel_hw_t* control;

    testTDMInit(testDefaultTDMConfig());
    data = dma_channel_hw_addr((uint) g_tdm.outputDataChannel);
    control = dma_channel_hw_addr((uint) g_tdm.outputControlChannel);

    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t) &pio->txf[g_tdm.sm],
        data->write_addr);
    TEST_ASSERT_EQUAL_UINT32(kTDMInterleavedBlockSize,
        dma_debug_hw->ch[g_tdm.outputDataChannel].dbg_tcr);
    TEST_ASSERT_TRUE(data->al1_ctrl & DMA_CH0_CTRL_TRIG_INCR_READ_BITS);
    TEST_ASSERT_FALSE(data->al1_ctrl & DMA_CH0_CTRL_TRIG_INCR_WRITE_BITS);
    TEST_ASSERT_EQUAL_UINT32(pio_get_dreq(pio, (uint) g_tdm.sm, true),
        testDMAControlField(data->al1_ctrl, DMA_CH0_CTRL_TRIG_TREQ_SEL_BITS,
            DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB));
    TEST_ASSERT_EQUAL_UINT32(g_tdm.outputControlChannel,
        testDMAControlField(data->al1_ctrl, DMA_CH0_CTRL_TRIG_CHAIN_TO_BITS,
            DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB));

    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t) g_tdm.outputBufferPointers,
        control->read_addr);
    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t)
        &dma_hw->ch[g_tdm.outputDataChannel].al3_read_addr_trig,
        control->write_addr);
    TEST_ASSERT_EQUAL_UINT32(3, testDMAControlField(control->al1_ctrl,
        DMA_CH0_CTRL_TRIG_RING_SIZE_BITS, DMA_CH0_CTRL_TRIG_RING_SIZE_LSB));
    TEST_ASSERT_FALSE(control->al1_ctrl & DMA_CH0_CTRL_TRIG_RING_SEL_BITS);
}

static void testTDMInitConfiguresInputDMA(void) {
    PIO pio = TEST_PIO;
    dma_channel_hw_t* data;
    dma_channel_hw_t* control;

    testTDMInit(testDefaultTDMConfig());
    data = dma_channel_hw_addr((uint) g_tdm.inputDataChannel);
    control = dma_channel_hw_addr((uint) g_tdm.inputControlChannel);

    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t) &pio->rxf[g_tdm.sm],
        data->read_addr);
    TEST_ASSERT_EQUAL_UINT32(kTDMInterleavedBlockSize,
        dma_debug_hw->ch[g_tdm.inputDataChannel].dbg_tcr);
    TEST_ASSERT_FALSE(data->al1_ctrl & DMA_CH0_CTRL_TRIG_INCR_READ_BITS);
    TEST_ASSERT_TRUE(data->al1_ctrl & DMA_CH0_CTRL_TRIG_INCR_WRITE_BITS);
    TEST_ASSERT_EQUAL_UINT32(pio_get_dreq(pio, (uint) g_tdm.sm, false),
        testDMAControlField(data->al1_ctrl, DMA_CH0_CTRL_TRIG_TREQ_SEL_BITS,
            DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB));
    TEST_ASSERT_EQUAL_UINT32(g_tdm.inputControlChannel,
        testDMAControlField(data->al1_ctrl, DMA_CH0_CTRL_TRIG_CHAIN_TO_BITS,
            DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB));

    // The library relies on this channel's interrupt.
    TEST_ASSERT_FALSE(data->al1_ctrl & DMA_CH0_CTRL_TRIG_IRQ_QUIET_BITS);

    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t) g_tdm.inputBufferPointers,
        control->read_addr);
    TEST_ASSERT_EQUAL_UINT32((uint32_t) (uintptr_t)
        &dma_hw->ch[g_tdm.inputDataChannel].al2_write_addr_trig,
        control->write_addr);
    TEST_ASSERT_EQUAL_UINT32(3, testDMAControlField(control->al1_ctrl,
        DMA_CH0_CTRL_TRIG_RING_SIZE_BITS, DMA_CH0_CTRL_TRIG_RING_SIZE_LSB));
    TEST_ASSERT_FALSE(control->al1_ctrl & DMA_CH0_CTRL_TRIG_RING_SEL_BITS);
}

static void testTDMNextBuffersReturnsMatchingPairs(void) {
    const int32_t* input;
    int32_t* output;

    testTDMInit(testDefaultTDMConfig());

    PioI2S_TDM_nextBuffers(&g_tdm, &input, &output);
    TEST_ASSERT_EQUAL_PTR(&g_tdmInput[0], input);
    TEST_ASSERT_EQUAL_PTR(&g_tdmOutput[0], output);

    PioI2S_TDM_nextBuffers(&g_tdm, &input, &output);
    TEST_ASSERT_EQUAL_PTR(&g_tdmInput[kTDMInterleavedBlockSize], input);
    TEST_ASSERT_EQUAL_PTR(&g_tdmOutput[kTDMInterleavedBlockSize], output);

    PioI2S_TDM_nextBuffers(&g_tdm, &input, &output);
    TEST_ASSERT_EQUAL_PTR(&g_tdmInput[0], input);
    TEST_ASSERT_EQUAL_PTR(&g_tdmOutput[0], output);
}

static void testTDMBlocksRoundTrip(void) {
    enum { kNumSlots = 4, kBlockSize = 2 };
    const int32_t interleaved[kNumSlots * kBlockSize] = {
        0, 0x40000000, INT32_MIN, -0x40000000,
        0x20000000, 0x10000000, -0x20000000, 0x30000000
    };
    const float expected[kNumSlots][kBlockSize] = {
        {0.0f, 0.25f}, {0.5f, 0.125f}, {-1.0f, -0.25f}, {-0.5f, 0.375f}
    };
    float samples[kNumSlots][kBlockSize] = {{0}};
    float* const blocks[kNumSlots] = {
        samples[0], samples[1], samples[2], samples[3]
    };
    int32_t output[kNumSlots * kBlockSize] = {0};

    PioI2S_TDM_readBlocks(interleaved, kNumSlots, kBlockSize, blocks);
    for (size_t slot = 0; slot < kNumSlots; slot++) {
        for (size_t i = 0; i < kBlockSize; i++) {
            TEST_ASSERT_EQUAL_FLOAT(expected[slot][i], samples[slot][i]);
        }
    }

    PioI2S_TDM_writeBlocks(blocks, kNumSlots, kBlockSize, output);
    for (size_t i = 0; i < kNumSlots * kBlockSize; i++) {
        TEST_ASSERT_INT32_WITHIN(1, interleaved[i], output[i]);
    }
}

#ifdef PIOI2S_TEST_HOST

static void testTDMInitPreloadsBitCounters(void) {
    // Every instruction holds the bit clock high with its side-set bit.
    const uint16_t expected[] = {
        0x90a0, // pull block
        0xb027, // mov x, osr
        0xb047, // mov y, osr
        0x7060  // out null, 32
    };

    testTDMInit(testDefaultTDMConfig());

    TEST_ASSERT_EQUAL_UINT32(kTDMBitsPerFrame - 2, TEST_PIO->txf[g_tdm.sm]);
    TEST_ASSERT_EQUAL_UINT(4, mockPIONumExecuted);
    for (uint i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX16(expected[i], mockPIOExecuted[i]);
    }
}

static void testTDMStartEnablesStateMachine(void) {
    testTDMInit(testDefaultTDMConfig());
    TEST_ASSERT_FALSE(testPioIsSMEnabled(TEST_PIO, (uint) g_tdm.sm));

    PioI2S_TDM_start(&g_tdm);
    TEST_ASSERT_TRUE(testPioIsSMEnabled(TEST_PIO, (uint) g_tdm.sm));
}

static void initTDMWithUnsupportedRatio(void) {
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();
    config.mclkRate = 12288000;
    config.sampleRate = 96000;
    PioI2S_TDM_selectProgram(&config);
}

static void initTDMWithSlowSystemClock(void) {
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();
    mockClockSetSysSpeed(125000000);
    PioI2S_TDM_selectProgram(&config);
}

static void initTDMWithHighPin(void) {
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();

    // MCLK would be on GPIO 32.
    config.dataInPin = 31;
    PioI2S_TDM_init(&g_tdm, &config, g_tdmOutput, g_tdmInput, testTDMHandler);
}

static void initTDMWithInvalidDMAIRQ(void) {
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();
    config.dmaIRQ = 42;
    PioI2S_TDM_init(&g_tdm, &config, g_tdmOutput, g_tdmInput, testTDMHandler);
}

static void testTDMPanicsOnInvalidConfig(void) {
    char message[128];

    TEST_ASSERT_TRUE(testRunExpectingPanic(
        initTDMWithUnsupportedRatio, message));
    TEST_ASSERT_EQUAL_STRING(
        "The 12288000 Hz MCLK must be 2 or 4 times the bit clock.",
        message);

    TEST_ASSERT_TRUE(testRunExpectingPanic(initTDMWithHighPin, message));
    TEST_ASSERT_EQUAL_STRING("TDM data in pin 31 is not supported.", message);

    TEST_ASSERT_TRUE(testRunExpectingPanic(initTDMWithInvalidDMAIRQ, message));
    TEST_ASSERT_EQUAL_STRING("Invalid DMA IRQ 42.", message);

    TEST_ASSERT_TRUE(testRunExpectingPanic(
        initTDMWithSlowSystemClock, message));
    TEST_ASSERT_EQUAL_STRING(
        "The system clock is too slow for a 24576000 Hz MCLK.",
        message);
}

#endif // PIOI2S_TEST_HOST

#ifdef PIOI2S_TEST_DEVICE

// Needs no jumpers or codec: a PWM channel stands in for the oscillator, and
// the data in and data out share a pin, so every word sent is received.
static void runTDMLoopbackTest(int32_t sampleRate) {
    // 153600000 / 6 = 25600000, which is 50000 * 4 * 32 * 4.
    const uint kSysClocksPerMclk = 6;
    const uint kMclkPin = kTDMDataOutPin + 1;
    const uint32_t blocksToWait = 300;
    const uint64_t expectedDuration = (uint64_t) blocksToWait *
        TEST_BLOCK_SIZE * 1000000ull / (uint32_t) sampleRate;
    struct PioI2S_TDM_Config config = testDefaultTDMConfig();
    uint pwmSlice = pwm_gpio_to_slice_num(kMclkPin);
    uint64_t start;
    uint64_t elapsed;

    set_sys_clock_khz(153600, true);
    config.mclkRate = 25600000;
    config.sampleRate = sampleRate;
    config.dataInPin = kTDMDataOutPin;

    for (uint32_t i = 0; i < kTDMDoubleBufferSize; i++) {
        g_tdmOutput[i] = (int32_t) ((i + 1) * 0x9e3779b1u);
        g_tdmInput[i] = 0;
    }

    testTDMInit(config);
    PioI2S_TDM_start(&g_tdm);

    gpio_set_function(kMclkPin, GPIO_FUNC_PWM);
    pwm_set_wrap(pwmSlice, kSysClocksPerMclk - 1);
    pwm_set_gpio_level(kMclkPin, kSysClocksPerMclk / 2);
    start = time_us_64();
    pwm_set_enabled(pwmSlice, true);

    while (*(volatile uint64_t*) &g_tdm.numBlocksTransferred < blocksToWait &&
        time_us_64() - start < expectedDuration * 2 + 100000) {
        tight_loop_contents();
    }
    elapsed = time_us_64() - start;
    pwm_set_enabled(pwmSlice, false);

    TEST_ASSERT_TRUE(g_tdm.numBlocksTransferred >= blocksToWait);
    TEST_ASSERT_INT64_WITHIN((int64_t) (expectedDuration / 20),
        (int64_t) expectedDuration, (int64_t) elapsed);
    TEST_ASSERT_EQUAL_HEX32_ARRAY(g_tdmOutput, g_tdmInput,
        kTDMDoubleBufferSize);
}

static void testTDMLoopbackAtQuarterMclk(void) {
    runTDMLoopbackTest(50000);
}

static void testTDMLoopbackAtHalfMclk(void) {
    runTDMLoopbackTest(100000);
}

#endif // PIOI2S_TEST_DEVICE

static inline void runTDMTests(void) {
    RUN_TEST(testTDMSelectsProgramForClockRatio);
    RUN_TEST(testTDMInitConfiguresInstanceFields);
    RUN_TEST(testTDMInitConfiguresPIOStateMachine);
    RUN_TEST(testTDMInitConfiguresOutputDMA);
    RUN_TEST(testTDMInitConfiguresInputDMA);
    RUN_TEST(testTDMNextBuffersReturnsMatchingPairs);
    RUN_TEST(testTDMBlocksRoundTrip);
#ifdef PIOI2S_TEST_HOST
    RUN_TEST(testTDMInitPreloadsBitCounters);
    RUN_TEST(testTDMStartEnablesStateMachine);
    RUN_TEST(testTDMPanicsOnInvalidConfig);
#endif
#ifdef PIOI2S_TEST_DEVICE
    RUN_TEST(testTDMLoopbackAtQuarterMclk);
    RUN_TEST(testTDMLoopbackAtHalfMclk);
#endif
}

#endif // TEST_TDM_TESTS_H
