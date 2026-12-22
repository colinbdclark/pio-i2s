/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#ifndef PIOI2S_TDM_H
#define PIOI2S_TDM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "pio-i2s-tdm.pio.h"

#define PioI2S_TDM_BITS_PER_SLOT 32

#define PioI2S_TDM_MIN_SYS_CLOCKS_PER_MCLK 6

/**
 * @brief Configuration for a TDM instance.
 *
 * All pins must be between GPIO 0 and 31.
 */
struct PioI2S_TDM_Config {
    /**
     * @brief The data output pin connected to the codec's data input.
     */
    int dataOutPin;

    /**
     * @brief The data input pin connected to the codec's data output.
     *
     * The external main clock (MCLK) must be connected to the next pin.
     */
    int dataInPin;

    /**
     * @brief The bit clock output pin.
     *
     * Word select is on the next pin.
     */
    int bclkPin;

    /**
     * @brief The frequency of MCLK in Hz.
     *
     * This must be two or four times the bit clock, which is
     * sampleRate * numSlots * 32.
     */
    int32_t mclkRate;

    /**
     * @brief The sample rate in Hz.
     */
    int32_t sampleRate;

    /**
     * @brief The number of 32-bit slots in a frame.
     */
    int numSlots;

    /**
     * @brief The audio sample block size.
     */
    int blockSize;

    /**
     * @brief The DMA interrupt to use.
     */
    uint dmaIRQ;

    /**
     * @brief The PIO instance to use.
     */
    PIO pio;
};

/**
 * @brief The PioI2S_TDM object, a full duplex TDM driver.
 * Generates bit clock and word select from an external main clock (MCLK).
 */
struct PioI2S_TDM {
    /**
     * @brief A pointer to the configuration for this instance.
     */
    struct PioI2S_TDM_Config* config;

    /**
     * @brief The PIO state machine index.
     */
    int sm;

    /**
     * @brief The PIO program for the configured clock ratio.
     */
    const struct pio_program* program;

    /**
     * @brief The program's instruction memory offset.
     */
    int programOffset;

    /**
     * @brief The index of the output data DMA channel.
     */
    int outputDataChannel;

    /**
     * @brief The index of the output control DMA channel.
     */
    int outputControlChannel;

    /**
     * @brief The index of the input data DMA channel.
     */
    int inputDataChannel;

    /**
     * @brief The index of the input control DMA channel.
     */
    int inputControlChannel;

    /**
     * @brief The number of samples in a block across all slots.
     */
    size_t interleavedBlockSize;

    /**
     * @brief The size of the double buffers.
     */
    size_t doubleBufferSize;

    /**
     * @brief The monotonic hardware clock time when TDM started.
     */
    uint64_t startTime;

    /**
     * @brief The number of completed input blocks.
     */
    uint64_t numBlocksTransferred;

    /**
     * @brief The output buffer, twice the size of an interleaved block.
     *
     * The caller is responsible for allocating this buffer.
     */
    int32_t* outputDoubleBuffer;

    /**
     * @brief The input buffer, twice the size of an interleaved block.
     *
     * The caller is responsible for allocating this buffer.
     */
    int32_t* inputDoubleBuffer;

    /**
     * @brief Stores the addresses of the output buffers.
     */
    __attribute__((aligned(8))) int32_t* outputBufferPointers[2];

    /**
     * @brief Stores the addresses of the input buffers.
     */
    __attribute__((aligned(8))) int32_t* inputBufferPointers[2];

    /**
     * @brief The index of the current pair of buffers.
     */
    int32_t bufferPointerIdx;

    /**
     * @brief A pointer to the DMA interrupt handler function.
     */
    void(*dmaHandler)(void);

    /**
     * @brief The DMA interrupt index.
     */
    uint dmaIRQIdx;
};

/**
 * @brief Selects the PIO program for the configured clock ratio.
 *
 * Will panic if:
 * - MCLK isn't 2x or 4x the bit clock
 * - the system clock is too slow to follow MCLK
 *
 * @param config the configuration
 * @return the PIO program to use
 */
const struct pio_program* PioI2S_TDM_selectProgram(
    const struct PioI2S_TDM_Config* config);

/**
 * @brief Loads the PIO program and configures the state machine.
 *
 * @param self the PioI2S_TDM instance
 */
void PioI2S_TDM_initPIOProgram(struct PioI2S_TDM* self);

/**
 * @brief Initializes the DMA channels and interrupt handler.
 *
 * @param self the PioI2S_TDM instance
 */
void PioI2S_TDM_initDMA(struct PioI2S_TDM* self);

/**
 * @brief Initializes a PioI2S_TDM instance.
 *
 * Each buffer must be large enough to hold
 * blockSize * numSlots * 2 samples.
 *
 * @param self the PioI2S_TDM instance
 * @param config the configuration for the instance
 * @param outputDoubleBuffer the output buffer to use
 * @param inputDoubleBuffer the input buffer to use
 * @param dmaHandler the DMA interrupt handler function
 */
void PioI2S_TDM_init(struct PioI2S_TDM* self,
    struct PioI2S_TDM_Config* config, int32_t* outputDoubleBuffer,
    int32_t* inputDoubleBuffer, void(*dmaHandler)(void));

/**
 * @brief Starts sending and receiving audio.
 *
 * Audio is not transferred until MCLK is running.
 *
 * @param self the PioI2S_TDM instance
 */
void PioI2S_TDM_start(struct PioI2S_TDM* self);

/**
 * @brief Selects the buffers to use during the current DMA interrupt.
 *
 * This function should only be called within the DMA interrupt handler.
 *
 * @param self the PioI2S_TDM instance
 * @param input will be set to the block that was just received
 * @param output will be set to the block to fill
 */
void PioI2S_TDM_nextBuffers(struct PioI2S_TDM* self,
    const int32_t** input, int32_t** output);

/**
 * @brief Clears the DMA interrupt flag for the input data channel.
 *
 * This function must be called at the end of the DMA
 * interrupt handler.
 *
 * @param self the PioI2S_TDM instance
 */
void PioI2S_TDM_endDMAInterruptHandler(struct PioI2S_TDM* self);

/**
 * @brief Converts a 32-bit signed integer to a float between -1.0 and 1.0.
 *
 * @param sample the sample to convert
 * @return float the converted sample
 */
float PioI2S_TDM_int32ToFloat(int32_t sample);

/**
 * @brief Converts an interleaved input buffer to non-interleaved float blocks.
 *
 * @param interleavedInput the input buffer to read from
 * @param numSlots the number of slots
 * @param blockSize the block size
 * @param blocks an array of numSlots pointers to blocks to write into
 */
void PioI2S_TDM_readBlocks(const int32_t* interleavedInput,
    size_t numSlots, size_t blockSize, float* const* blocks);

/**
 * @brief Converts non-interleaved float blocks to an interleaved output buffer.
 *
 * @param blocks an array of numSlots pointers to blocks to read from
 * @param numSlots the number of slots
 * @param blockSize the block size
 * @param interleavedOutput the output buffer to write into
 */
void PioI2S_TDM_writeBlocks(float* const* blocks,
    size_t numSlots, size_t blockSize, int32_t* interleavedOutput);

#ifdef __cplusplus
}
#endif

#endif /* PIOI2S_TDM_H */
