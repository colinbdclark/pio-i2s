/*
* Copyright 2025-6 The pio-i2s Contributors.
* Licensed under the BSD-3 License.
*/

#include <string.h>
#include <pico/stdlib.h>
#include <pico/time.h>
#include <hardware/clocks.h>
#include <hardware/dma.h>
#include <hardware/irq.h>
#include <pio-i2s-config.h>
#include <pio-i2s.h>
#include <pio-i2s-tdm.h>

static void verifyPin(const char* name, int firstPin, int numPins) {
    if (firstPin < 0 || firstPin + numPins > 32) {
        panic("TDM %s pin %d is not supported.", name, firstPin);
    }
}

const struct pio_program* PioI2S_TDM_selectProgram(
    const struct PioI2S_TDM_Config* config) {
    int64_t mclkRate = config->mclkRate;
    int64_t bclkRate = (int64_t) config->sampleRate * config->numSlots *
        PioI2S_TDM_BITS_PER_SLOT;

    if ((int64_t) clock_get_hz(clk_sys) <
        mclkRate * PioI2S_TDM_MIN_SYS_CLOCKS_PER_MCLK) {
        panic("The system clock is too slow for a %ld Hz MCLK.",
            (long) config->mclkRate);
    }

    if (bclkRate > 0 && mclkRate == bclkRate * 4) {
        return &PioI2S_TDM_div4_program;
    }

    if (bclkRate > 0 && mclkRate == bclkRate * 2) {
        return &PioI2S_TDM_div2_program;
    }

    panic("The %ld Hz MCLK must be 2 or 4 times the bit clock.",
        (long) config->mclkRate);
}

void PioI2S_TDM_initPIOProgram(struct PioI2S_TDM* self) {
    struct PioI2S_TDM_Config* config = self->config;
    PIO pio = config->pio;
    uint sm = (uint) self->sm;
    uint wsPin = (uint) config->bclkPin + 1;
    uint mclkPin = (uint) config->dataInPin + 1;

    self->program = PioI2S_TDM_selectProgram(config);
    self->programOffset = pio_add_program(pio, self->program);
    uint offset = (uint) self->programOffset;
    pio_sm_config sm_config = self->program == &PioI2S_TDM_div4_program ?
        PioI2S_TDM_div4_program_get_default_config(offset) :
        PioI2S_TDM_div2_program_get_default_config(offset);

    pio_gpio_init(pio, config->dataOutPin);
    pio_gpio_init(pio, config->bclkPin);
    pio_gpio_init(pio, wsPin);
    pio_gpio_init(pio, config->dataInPin);
    pio_gpio_init(pio, mclkPin);
    sm_config_set_out_pins(&sm_config, config->dataOutPin, 1);
    sm_config_set_set_pins(&sm_config, wsPin, 1);
    sm_config_set_sideset_pin_base(&sm_config, config->bclkPin);
    sm_config_set_in_pin_base(&sm_config, config->dataInPin);
    sm_config_set_out_shift(&sm_config, false, true, PioI2S_TDM_BITS_PER_SLOT);
    sm_config_set_in_shift(&sm_config, false, true, PioI2S_TDM_BITS_PER_SLOT);
    pio_sm_init(pio, sm, offset, &sm_config);

    // Both clocks idle high.
    uint32_t clockMask = 3u << config->bclkPin;
    uint32_t outputMask = clockMask | (1u << config->dataOutPin);
    uint32_t inputMask = 3u << config->dataInPin;
    pio_sm_set_pins_with_mask(pio, sm, clockMask, outputMask);
    pio_sm_set_pindirs_with_mask(pio, sm, outputMask, outputMask | inputMask);

    // Preload the bit counters, then empty the output shift register
    // so that the first bit sent comes from the output buffer.
    uint idle = pio_encode_sideset(1, 1);
    uint32_t bitsPerFrame =
        (uint32_t) config->numSlots * PioI2S_TDM_BITS_PER_SLOT;
    pio_sm_put(pio, sm, bitsPerFrame - 2);
    pio_sm_exec(pio, sm, pio_encode_pull(false, true) | idle);
    pio_sm_exec(pio, sm, pio_encode_mov(pio_x, pio_osr) | idle);
    pio_sm_exec(pio, sm, pio_encode_mov(pio_y, pio_osr) | idle);
    pio_sm_exec(pio, sm, pio_encode_out(pio_null, 32) | idle);
}

static void initControlChannel(int controlChannel, io_rw_32* addressTrigger,
    int32_t** bufferPointers) {
    dma_channel_config config = dma_channel_get_default_config(controlChannel);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, true);
    channel_config_set_write_increment(&config, false);
    channel_config_set_ring(&config, false, 3);

    dma_channel_configure(controlChannel, &config, addressTrigger,
        bufferPointers, 1, false);
}

static void initOutputChannels(struct PioI2S_TDM* self) {
    PIO pio = self->config->pio;
    dma_channel_config config = dma_channel_get_default_config(
        self->outputDataChannel);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, true);
    channel_config_set_write_increment(&config, false);
    channel_config_set_dreq(&config, pio_get_dreq(pio, self->sm, true));
    channel_config_set_chain_to(&config, self->outputControlChannel);

    dma_channel_configure(self->outputDataChannel, &config,
        &pio->txf[self->sm],
        NULL, // Read address is set by the control channel.
        self->interleavedBlockSize, false);
    initControlChannel(self->outputControlChannel,
        &dma_hw->ch[self->outputDataChannel].al3_read_addr_trig,
        self->outputBufferPointers);
}

static void initInputChannels(struct PioI2S_TDM* self) {
    PIO pio = self->config->pio;
    dma_channel_config config = dma_channel_get_default_config(
        self->inputDataChannel);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);
    channel_config_set_dreq(&config, pio_get_dreq(pio, self->sm, false));
    channel_config_set_chain_to(&config, self->inputControlChannel);

    dma_channel_configure(self->inputDataChannel, &config,
        NULL, // Write address is set by the control channel.
        &pio->rxf[self->sm],
        self->interleavedBlockSize, false);
    initControlChannel(self->inputControlChannel,
        &dma_hw->ch[self->inputDataChannel].al2_write_addr_trig,
        self->inputBufferPointers);
}

void PioI2S_TDM_initDMA(struct PioI2S_TDM* self) {
    initOutputChannels(self);
    initInputChannels(self);

    // Only the input channel interrupts.
    // A newly claimed channel can retain a stale completion flag,
    // so clear it before enabling the IRQ.
    dma_irqn_acknowledge_channel(self->dmaIRQIdx, self->inputDataChannel);
    dma_irqn_set_channel_enabled(self->dmaIRQIdx, self->inputDataChannel, true);
    irq_set_exclusive_handler(self->config->dmaIRQ, self->dmaHandler);
    irq_set_enabled(self->config->dmaIRQ, true);
}

void PioI2S_TDM_init(struct PioI2S_TDM* self,
    struct PioI2S_TDM_Config* config, int32_t* outputDoubleBuffer,
    int32_t* inputDoubleBuffer, void(*dmaHandler)(void)) {
    if (config->dmaIRQ != DMA_IRQ_0 && config->dmaIRQ != DMA_IRQ_1) {
        panic("Invalid DMA IRQ %u.", config->dmaIRQ);
    }
    verifyPin("data out", config->dataOutPin, 1);
    verifyPin("data in", config->dataInPin, 2);
    verifyPin("bit clock", config->bclkPin, 2);

    self->config = config;
    self->sm = pio_claim_unused_sm(config->pio, true);
    self->outputDataChannel = dma_claim_unused_channel(true);
    self->outputControlChannel = dma_claim_unused_channel(true);
    self->inputDataChannel = dma_claim_unused_channel(true);
    self->inputControlChannel = dma_claim_unused_channel(true);
    self->interleavedBlockSize = (size_t) config->blockSize *
        (size_t) config->numSlots;
    self->doubleBufferSize = self->interleavedBlockSize * 2;
    self->startTime = 0;
    self->numBlocksTransferred = 0;
    self->outputDoubleBuffer = outputDoubleBuffer;
    self->inputDoubleBuffer = inputDoubleBuffer;
    self->outputBufferPointers[0] = &outputDoubleBuffer[0];
    self->outputBufferPointers[1] =
        &outputDoubleBuffer[self->interleavedBlockSize];
    self->inputBufferPointers[0] = &inputDoubleBuffer[0];
    self->inputBufferPointers[1] =
        &inputDoubleBuffer[self->interleavedBlockSize];
    self->bufferPointerIdx = 0;
    self->dmaHandler = dmaHandler;
    self->dmaIRQIdx = config->dmaIRQ - DMA_IRQ_0;

    PioI2S_TDM_initPIOProgram(self);
    PioI2S_TDM_initDMA(self);
}

void PioI2S_TDM_start(struct PioI2S_TDM* self) {
    self->startTime = time_us_64();
    dma_start_channel_mask((1u << self->outputControlChannel) |
        (1u << self->inputControlChannel));

    // The first slot must already be waiting when the first frame starts.
    while (pio_sm_is_tx_fifo_empty(self->config->pio, self->sm)) {
        tight_loop_contents();
    }
    pio_sm_set_enabled(self->config->pio, self->sm, true);
}

void PioI2S_TDM_nextBuffers(struct PioI2S_TDM* self,
    const int32_t** input, int32_t** output) {
    *input = self->inputBufferPointers[self->bufferPointerIdx];
    *output = self->outputBufferPointers[self->bufferPointerIdx];
    self->bufferPointerIdx = 1 - self->bufferPointerIdx;
#if PioI2S_ZERO_ON_UNDERRUN
    memset(*output, 0, self->interleavedBlockSize * sizeof(**output));
#endif
}

void PioI2S_TDM_endDMAInterruptHandler(struct PioI2S_TDM* self) {
    self->numBlocksTransferred++;
    dma_irqn_acknowledge_channel(self->dmaIRQIdx, self->inputDataChannel);
}

float PioI2S_TDM_int32ToFloat(int32_t sample) {
    return (float) sample * (1.0f / 2147483648.0f);
}

void PioI2S_TDM_readBlocks(const int32_t* interleavedInput,
    size_t numSlots, size_t blockSize, float* const* blocks) {
    for (size_t i = 0; i < blockSize; i++) {
        for (size_t slot = 0; slot < numSlots; slot++) {
            blocks[slot][i] = PioI2S_TDM_int32ToFloat(
                interleavedInput[i * numSlots + slot]);
        }
    }
}

void PioI2S_TDM_writeBlocks(float* const* blocks,
    size_t numSlots, size_t blockSize, int32_t* interleavedOutput) {
    for (size_t i = 0; i < blockSize; i++) {
        for (size_t slot = 0; slot < numSlots; slot++) {
            interleavedOutput[i * numSlots + slot] =
                PioI2s_floatToInt32(blocks[slot][i]);
        }
    }
}
