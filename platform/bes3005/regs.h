#ifndef KOZA_BES3005_REGS_H
#define KOZA_BES3005_REGS_H
// BES3005 peripheral blocks used by Koza, as found on T1
// (docs/hardware.md, docs/codec-interface.md). Offsets inside a block stay
// with the code that drives it; memory addresses are in memory_map.h.
#include <stdint.h>

#define BES_CMU 0x40000000u    // clocks, resets, boot mode (codec-interface.md section 10)
#define BES_GPIO 0x40001000u   // GPIO data and direction; input at 0x50
#define BES_WDT 0x40002000u    // SP805 watchdog
#define BES_TIMER0 0x40004000u // TIMER0, a free-running 16 kHz downcounter at 0x04
#define BES_ISPI 0x40008000u   // internal SPI to the PMU, the analog codec and the USB PHY
#define BES_IOMUX 0x4000d000u  // pad function, voltage domain and pull-ups
#define BES_DMA 0x40130000u    // audio DMA; channels at 0x100 + 0x20 * n
#define BES_FLASH 0x40140000u  // NOR flash controller (SDK reg_norflaship_v2.h)
#define BES_USB 0x40180000u    // DWC2 USB controller
#define BES_USBIF 0x401c0000u  // USB interface block: PHY suspend (0x00), 48 MHz select (0x08)
#define BES_CODEC 0x40300000u  // digital codec: FIFO, ADC, DAC, resamplers, IIR

// CMU words.
#define BES_CMU_HCLK_ENABLE (BES_CMU + 0x00u)
#define BES_CMU_OCLK_ENABLE (BES_CMU + 0x10u)
#define BES_CMU_HRESET_SET (BES_CMU + 0x34u)
#define BES_CMU_HRESET_CLR (BES_CMU + 0x38u)
#define BES_CMU_ORESET_SET (BES_CMU + 0x44u)
#define BES_CMU_ORESET_CLR (BES_CMU + 0x48u)
#define BES_CMU_PCLK_ENABLE (BES_CMU + 0x08u)
#define BES_CMU_RESET_SET (BES_CMU + 0x3cu) // bit 15: global reset
#define BES_CMU_BOOT_MODE (BES_CMU + 0x50u)
#define BES_CMU_CLK_ENABLE (BES_CMU + 0x60u)
#define BES_CMU_CLK_DISABLE (BES_CMU + 0x64u)
#define BES_CMU_CODEC_CLK (BES_CMU + 0xa4u) // 0x202 as the loader leaves it
#define BES_CMU_SYS_DIV (BES_CMU + 0xa8u)
#define BES_CMU_AC (BES_CMU + 0xacu) // 0x0a418820 as the loader leaves it; meaning unknown

// Codec words the analog start checks as well as the engine: the codec
// must be idle before the analog side is touched.
#define BES_CODEC_CONFIG 0x00u
#define BES_CODEC_DAC 0x8cu
#define BES_CODEC_GAIN0 0x90u
#define BES_CODEC_GAIN1 0x94u
#define BES_CODEC_DAC_OFF 0x150200u // BES_CODEC_DAC with the DAC stopped

// Cortex-M4 system words (ARMv7-M).
#define ARM_SYST_CSR 0xe000e010u  // SysTick control
#define ARM_NVIC_ISER 0xe000e100u // interrupt set-enable, 8 words
#define ARM_NVIC_ICER 0xe000e180u // interrupt clear-enable, 8 words
#define ARM_NVIC_ICPR 0xe000e280u // interrupt clear-pending, 8 words
#define ARM_SCB_VTOR 0xe000ed08u  // vector table offset
#define BES_USB_IRQ 7u            // DWC2 interrupt (SDK best3001.h USB_IRQn)

#define BES_REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
