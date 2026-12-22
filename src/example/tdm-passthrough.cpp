/*
Copyright 2025-6 The pio-i2s Contributors.
Licensed under the BSD-3 License.
*/

// Copies four inputs to four outputs through a
// TDM128 codec whose 24.576 MHz main clock (MCLK)
// comes from an oscillator on the codec's board.
//
// The codec must already be configured with:
// 32-bit slots, I2S-compatible TDM, bit clock and word select as inputs.

#include "hardware/dma.h"
#include "pico/stdlib.h"
#include <pio-i2s-tdm.h>

#define BLOCK_SIZE 16
#define NUM_SLOTS 4
#define DOUBLE_BUFFER_SIZE (BLOCK_SIZE * NUM_SLOTS * 2)

PioI2S_TDM_Config tdmConfig = {
    .dataOutPin = 18,
    .dataInPin = 19, // MCLK is on GPIO 20.
    .bclkPin = 16, // Word select is on GPIO 17.
    .mclkRate = 24576000,
    .sampleRate = 48000,
    .numSlots = NUM_SLOTS,
    .blockSize = BLOCK_SIZE,
    .dmaIRQ = DMA_IRQ_0,
    .pio = pio0
};

PioI2S_TDM tdm;
int32_t output[DOUBLE_BUFFER_SIZE] = {0};
int32_t input[DOUBLE_BUFFER_SIZE] = {0};
float samples[NUM_SLOTS][BLOCK_SIZE] = {};
float* const blocks[NUM_SLOTS] = {
    samples[0], samples[1], samples[2], samples[3]
};

void dmaHandler() {
    const int32_t* received;
    int32_t* bufferToFill;
    PioI2S_TDM_nextBuffers(&tdm, &received, &bufferToFill);

    PioI2S_TDM_readBlocks(received, NUM_SLOTS, BLOCK_SIZE, blocks);
    // Process the blocks here.
    PioI2S_TDM_writeBlocks(blocks, NUM_SLOTS, BLOCK_SIZE, bufferToFill);

    PioI2S_TDM_endDMAInterruptHandler(&tdm);
}

int main() {
    PioI2S_TDM_init(&tdm, &tdmConfig, output, input, dmaHandler);
    PioI2S_TDM_start(&tdm);

    while (true) {
        tight_loop_contents();
    }
}
