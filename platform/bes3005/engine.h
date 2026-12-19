#ifndef KOZA_ENGINE_H
#define KOZA_ENGINE_H
// Continuous codec duplex: RX on DMA channel 0, TX on channel 1.
// Facts and order: docs/codec-interface.md sections 3, 4 and 5.
// Polling only. Both chains stay a few nodes ahead of the hardware and end
// in a terminal node, so a stalled CPU stops the DMA instead of looping.
#include "../../core/pcm.h"
#include <stdbool.h>
#include <stdint.h>

struct engine_config {
    uint32_t adc_cfg;  // codec 0x80 while running (0x187f, or a sidetone value)
    uint32_t mic_gain; // codec 0x84 gain field, 4096 = 0 dB
    uint32_t dac_gain; // codec 0x90/0x94
    // Microphone IIR stages loaded at start, {-a1, -a2, b1, b2, b0} in Q27
    // (core/mic_filter.h), at most 8; none if mic_stages is 0.
    const int32_t (*mic_iir)[5];
    uint32_t mic_stages;
};

// Requires the loader baseline. The analog side must already be powered.
bool engine_start(const struct engine_config *config);
// Extend both chains, render TX and track rates. Call at least every 2 ms.
void engine_poll(void);
// Let both chains run out on silence, then restore the loader state.
void engine_stop(void);
bool engine_running(void);
// First fault, 0 if none.
unsigned engine_status(void);

// USB playback. Frames beyond the FIFO capacity are dropped and counted.
void engine_play(const struct stereo *frames, unsigned count);
// Forget queued playback, for example when the host closes the stream.
void engine_flush(void);
// True while the last rendered TX block held only zeros.
bool engine_tx_silent(void);

// Route the microphone through the loaded IIR stages, or around them. False
// without stages or when not running; fault 73 if the codec refuses.
bool engine_mic_filter(bool on);
bool engine_mic_filtered(void);

// Diagnostic: change the codec filter path while running. dac_bits are the
// DAC half-band bypass bits 11-13 of 0x8c, adc_cfg replaces 0x80, and shift
// divides the TX step by 2^shift for the bypassed stages. Fault 69 on failure.
bool engine_variant(uint32_t dac_bits, uint32_t adc_cfg, unsigned shift);

// Change the DAC digital gain (0x90/0x94, latched through 0x98) while
// running. Fault 70 if a write does not read back.
bool engine_dac_gain(uint32_t word);
// Replace the ADC config 0x80, for example to change the sidetone gain,
// while running. Fault 71 if the write does not read back.
bool engine_sidetone(uint32_t adc_cfg);
// The ADC config in force; the howl guard may have muted the sidetone.
uint32_t engine_adc_cfg(void);

struct engine_stats {
    // An underrun is an empty playback queue followed by more playback data;
    // a host that stops sending without closing the stream is not one.
    uint32_t rx_blocks, tx_blocks, underruns, dropped, rate_updates;
    uint32_t fifo; // mean playback queue depth over the last period, frames
    uint32_t step; // current TX resampler step, Q30
    // Most consecutive RX blocks with a near-full-scale sample, | the times
    // the howl guard muted the sidetone << 16.
    uint32_t howl;
    uint32_t last_underrun; // TX block of the last underrun, 0 if none
};
void engine_stats(struct engine_stats *stats);
#endif
