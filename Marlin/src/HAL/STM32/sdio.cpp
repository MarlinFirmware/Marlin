/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2020 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
 *
 * Based on Sprinter and grbl.
 * Copyright (c) 2011 Camiel Gubbels / Erik van der Zalm
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "../platforms.h"

#ifdef HAL_STM32

#include "../../inc/MarlinConfig.h"

#if ENABLED(ONBOARD_SDIO)

#include "sdio.h"
#include "../../sd/Sd2Card_sdio.h"

#include <stdint.h>
#include <stdbool.h>

#if defined(STM32F103xE) || defined(STM32F103xG)
  #include <stm32f1xx_hal_rcc_ex.h>
  #include <stm32f1xx_hal_sd.h>
#elif defined(STM32F4xx)
  #include <stm32f4xx_hal_rcc.h>
  #include <stm32f4xx_hal_dma.h>
  #include <stm32f4xx_hal_gpio.h>
  #include <stm32f4xx_hal_sd.h>
#elif defined(STM32F7xx)
  #include <stm32f7xx_hal_rcc.h>
  #include <stm32f7xx_hal_dma.h>
  #include <stm32f7xx_hal_gpio.h>
  #include <stm32f7xx_hal_sd.h>
#elif defined(STM32H7xx)
  #define SDIO_FOR_STM32H7
  #include <stm32h7xx_hal_rcc.h>
  #include <stm32h7xx_hal_dma.h>
  #include <stm32h7xx_hal_gpio.h>
  #include <stm32h7xx_hal_sd.h>
  // Arduino_Core_STM32 2.6.0 split PinMap_SD into per-signal maps and dropped this
  // declaration from PeripheralPins.h, but Marlin's variants still define the combined map.
  extern const PinMap PinMap_SD[];
#else
  #error "SDIO is only supported with STM32F103xE, STM32F103xG, STM32F4xx, STM32F7xx, and STM32H7xx."
#endif

// SDIO Max Clock (naming from STM Manual, don't change)
#define SDIOCLK 48000000

// Target Clock. A board can set SDIO_CLOCK in its pins file. Default is 18MHz, from STM32F1.
// STM32H7: 25 MHz, the SD default-speed maximum that every card supports.
// The divider rounds up, so the card gets the kernel clock / 2n at most:
// 25 MHz from the 50 MHz of the H723 variants, 24 MHz from the 48 MHz of the H743 ones.
// Above 25 MHz (up to 50 MHz) the card is switched to high speed first; a card that cannot stays at 25 MHz.
// For high speed use 50000000, and only on a board with short, clean wires to the card. Other values
// above 25 MHz may give no more than 25 MHz. There is no return to 25 MHz if transfers fail.
// The kernel clock goes to the card as it is when it is not above SDIO_CLOCK.
#ifndef SDIO_CLOCK
  #ifdef SDIO_FOR_STM32H7
    #define SDIO_CLOCK 25000000 // 25 MHz
  #else
    #define SDIO_CLOCK 18000000 // 18 MHz
  #endif
#endif

SD_HandleTypeDef hsd;  // SDIO structure

static uint32_t clock_to_divider(uint32_t clk) {
  #ifdef SDIO_FOR_STM32H7
    // SDMMC_CK frequency = sdmmc_ker_ck / [2 * CLKDIV], or sdmmc_ker_ck with CLKDIV 0.
    uint32_t sdmmc_clk = HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SDMMC);
    if (sdmmc_clk <= clk) return 0;
    return sdmmc_clk / (2U * clk) + (sdmmc_clk % (2U * clk) != 0);
  #else
    // limit the SDIO master clock to 8/3 of PCLK2. See STM32 Manuals
    // Also limited to no more than 48Mhz (SDIOCLK).
    const uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();
    clk = min(clk, (uint32_t)(pclk2 * 8 / 3));
    clk = min(clk, (uint32_t)SDIOCLK);
    // Round up divider, so we don't run the card over the speed supported,
    // and subtract by 2, because STM32 will add 2, as written in the manual:
    // SDIO_CK frequency = SDIOCLK / [CLKDIV + 2]
    return pclk2 / clk + (pclk2 % clk != 0) - 2;
  #endif
}

// Start the SDIO clock
void HAL_SD_MspInit(SD_HandleTypeDef *hsd) {
  UNUSED(hsd);
  #ifdef SDIO_FOR_STM32H7
    pinmap_pinout(PC_12, PinMap_SD);
    pinmap_pinout(PD_2,  PinMap_SD);
    pinmap_pinout(PC_8,  PinMap_SD);
    #if PINS_EXIST(SDIO_D1, SDIO_D2, SDIO_D3)  // Define D1-D3 only for 4-bit wide SDIO bus
      pinmap_pinout(PC_9,  PinMap_SD);
      pinmap_pinout(PC_10, PinMap_SD);
      pinmap_pinout(PC_11, PinMap_SD);
    #endif
    __HAL_RCC_SDMMC1_CLK_ENABLE();
    // Below the serial ports (1) and the stepper timer: the default 0 blocks the serial interrupt at
    // the end of a multi-block write, and a fast port (2 Mbaud: a byte every 5 µs) loses bytes.
    HAL_NVIC_SetPriority(SDMMC1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(SDMMC1_IRQn);
  #else
    __HAL_RCC_SDIO_CLK_ENABLE();
  #endif
}

#ifdef SDIO_FOR_STM32H7

  #define SD_TIMEOUT              1000 // ms
  // A card may be busy for 250 ms (SDXC: 500 ms), more than once in a long write. Less than the watchdog's 4 s, with SD_TIMEOUT before it.
  #define SD_WRITE_TIMEOUT        2500 // ms

  extern "C" void SDMMC1_IRQHandler(void) { HAL_SD_IRQHandler(&hsd); }

  // Wait until the card takes a new command
  static bool waitForCard() {
    const MTimeout24 timeout(SD_TIMEOUT);
    while (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER) if (timeout.elapsed()) return false;
    return true;
  }

  // Wait until the HAL has ended the transfer, also after an error
  static bool waitForTransfer(const MTimeout24 &timeout) {
    while (hsd.State == HAL_SD_STATE_BUSY) {
      if (timeout.pending()) continue;
      // Stop it: else the HAL stays busy and every later access fails. HAL_SD_Abort() can wait without an end when the card is gone.
      __HAL_SD_DISABLE_IT(&hsd, SDMMC_IT_DATAEND | SDMMC_IT_DCRCFAIL | SDMMC_IT_DTIMEOUT | SDMMC_IT_TXUNDERR | SDMMC_IT_RXOVERR);
      (void)SDMMC_CmdStopTransfer(hsd.Instance);
      const MTimeout24 stopping(10);  // IDMACTRL cannot change while the data path is active
      while (READ_BIT(hsd.Instance->STA, SDMMC_STA_DPSMACT) && stopping.pending()) { /* nada */ }
      hsd.Instance->DCTRL = 0;
      hsd.Instance->IDMACTRL = SDMMC_DISABLE_IDMA;
      __HAL_SD_CLEAR_FLAG(&hsd, SDMMC_STATIC_FLAGS);
      hsd.Context = SD_CONTEXT_NONE;
      hsd.State = HAL_SD_STATE_READY;
      return false;
    }
    return hsd.ErrorCode == HAL_SD_ERROR_NONE;
  }

  #ifdef SDIO_DEFERRED_WRITES

    /**
     * Deferred writes: SDIO_WriteBlocks() starts the transfer and returns, so the caller can work while
     * the card takes the data and programs it. The caller must not touch the data until the next SDIO
     * call, which first waits for the transfer (finishWrite). Only for a caller that knows this
     * (binary file transfer, with two buffers in turn), so it is off unless switched on.
     *
     * Deferred writes also leave the card's write command open: blocks that follow the last ones go out as
     * more data of the same command. Ending a command makes the card program what it has, which takes
     * longer than the data itself. Any other access ends it first (finishWrite).
     */
    static bool deferWrites = false, writePending = false, writeOpen = false,
                writeFailed = false;  // since deferred writes were switched on
    static MTimeout24 writeTimeout;
    static uint32_t nextBlock;        // the one that would go on with the open command

    // Wait until the card has the data of a deferred write
    static bool waitForWrite() {
      if (!writePending) return true;
      writePending = false;
      if (waitForTransfer(writeTimeout)) return true;
      writeOpen = false;              // an error has ended the command
      writeFailed = true;
      return false;
    }

    // Wait for a deferred write, and end its command
    static bool finishWrite() {
      if (!waitForWrite()) return false;
      if (writeOpen) {
        writeOpen = false;
        if (SDMMC_CmdStopTransfer(hsd.Instance) != SDMMC_ERROR_NONE) { writeFailed = true; return false; }
      }
      return true;
    }

    // Returns false if a deferred write failed since the last call, also if another access has met the error
    bool SDIO_DeferWrites(const bool on) {
      const bool ok = finishWrite() && !writeFailed;
      writeFailed = false;
      deferWrites = on;
      return ok;
    }

    // Start the write command as the HAL does, but without the stop at the end of the data
    static bool openWrite(const uint32_t block, const uint8_t *src, const uint32_t count) {
      HAL_NVIC_DisableIRQ(SDMMC1_IRQn);  // the end of the data must not come before the context below
      const bool ok = HAL_SD_WriteBlocks_DMA(&hsd, (uint8_t*)src, block, count) == HAL_OK;
      if (ok && deferWrites && count > 1) {
        hsd.Context = SD_CONTEXT_WRITE_SINGLE_BLOCK | SD_CONTEXT_DMA;  // the HAL stops only a multi-block write
        writeOpen = true;
      }
      HAL_NVIC_EnableIRQ(SDMMC1_IRQn);
      return ok;
    }

    // More data for the open command: like HAL_SD_WriteBlocks_DMA, with DTEN to start it instead of a command
    static bool continueWrite(const uint32_t block, const uint8_t *src, const uint32_t count) {
      if (block + count > hsd.SdCard.LogBlockNbr) return false;
      hsd.State = HAL_SD_STATE_BUSY;
      hsd.Context = SD_CONTEXT_WRITE_SINGLE_BLOCK | SD_CONTEXT_DMA;
      __HAL_SD_CLEAR_FLAG(&hsd, SDMMC_STATIC_DATA_FLAGS);
      hsd.Instance->DCTRL = 0;
      hsd.Instance->IDMABASE0 = (uint32_t)src;
      hsd.Instance->IDMACTRL = SDMMC_ENABLE_IDMA_SINGLE_BUFF;
      SDMMC_DataInitTypeDef config;
      config.DataTimeOut   = SDMMC_DATATIMEOUT;
      config.DataLength    = BLOCKSIZE * count;
      config.DataBlockSize = SDMMC_DATABLOCK_SIZE_512B;
      config.TransferDir   = SDMMC_TRANSFER_DIR_TO_CARD;
      config.TransferMode  = SDMMC_TRANSFER_MODE_BLOCK;
      config.DPSM          = SDMMC_DPSM_ENABLE;
      __HAL_SD_ENABLE_IT(&hsd, SDMMC_IT_DCRCFAIL | SDMMC_IT_DTIMEOUT | SDMMC_IT_TXUNDERR | SDMMC_IT_DATAEND);
      (void)SDMMC_ConfigData(hsd.Instance, &config);
      return true;
    }

  #endif // SDIO_DEFERRED_WRITES

  void HAL_SD_MspDeInit(SD_HandleTypeDef *hsd) {
    __HAL_RCC_SDMMC1_FORCE_RESET();   delay(10);
    __HAL_RCC_SDMMC1_RELEASE_RESET(); delay(10);
  }

  bool SDIO_Init() {
    HAL_StatusTypeDef sd_state = HAL_OK;
    #ifdef SDIO_DEFERRED_WRITES
      writeFailed |= writePending;    // what the card did not take yet is lost
      writePending = writeOpen = false;
    #endif
    if (hsd.Instance == SDMMC1) HAL_SD_DeInit(&hsd);

    // HAL SD initialization
    hsd.Instance = SDMMC1;
    hsd.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
    hsd.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
    hsd.Init.BusWide = SDMMC_BUS_WIDE_1B;
    hsd.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_DISABLE;
    hsd.Init.ClockDiv = clock_to_divider(_MIN(SDIO_CLOCK, 25000000));
    sd_state = HAL_SD_Init(&hsd);

    #if PINS_EXIST(SDIO_D1, SDIO_D2, SDIO_D3)
      if (sd_state == HAL_OK)
        sd_state = HAL_SD_ConfigWideBusOperation(&hsd, SDMMC_BUS_WIDE_4B);
    #endif

    #if SDIO_CLOCK > 25000000
      // High speed (up to 50 MHz). A card without it stays at 25 MHz.
      if (sd_state == HAL_OK && HAL_SD_ConfigSpeedBusOperation(&hsd, SDMMC_SPEED_MODE_HIGH) == HAL_OK)
        MODIFY_REG(hsd.Instance->CLKCR, SDMMC_CLKCR_CLKDIV, clock_to_divider(_MIN(SDIO_CLOCK, 50000000)));
    #endif

    return (sd_state == HAL_OK);
  }

#else // !SDIO_FOR_STM32H7

  #define SD_TIMEOUT               500 // ms

  // SDIO retries, configurable. Default is 3, from STM32F1
  #ifndef SDIO_READ_RETRIES
    #define SDIO_READ_RETRIES 3
  #endif

  // F4 supports one DMA for RX and another for TX, but Marlin will never
  // do read and write at same time, so we use the same DMA for both.
  DMA_HandleTypeDef hdma_sdio;

  #ifdef STM32F1xx
    #define DMA_IRQ_HANDLER DMA2_Channel4_5_IRQHandler
  #elif defined(STM32F4xx)
    #define DMA_IRQ_HANDLER DMA2_Stream3_IRQHandler
  #else
    #error "Unknown STM32 architecture."
  #endif

  extern "C" void SDIO_IRQHandler(void) { HAL_SD_IRQHandler(&hsd); }
  extern "C" void DMA_IRQ_HANDLER(void) { HAL_DMA_IRQHandler(&hdma_sdio); }

  /*
    SDIO_INIT_CLK_DIV is 118
    SDIO clock frequency is 48MHz / (TRANSFER_CLOCK_DIV + 2)
    SDIO init clock frequency should not exceed 400kHz = 48MHz / (118 + 2)

    Default TRANSFER_CLOCK_DIV is 2 (118 / 40)
    Default SDIO clock frequency is 48MHz / (2 + 2) = 12 MHz
    This might be too fast for stable SDIO operations

    MKS Robin SDIO seems stable with BusWide 1bit and ClockDiv 8 (i.e., 4.8MHz SDIO clock frequency)
    More testing is required as there are clearly some 4bit init problems.
  */

  void go_to_transfer_speed() {
    hsd.Init.ClockDiv = clock_to_divider(SDIO_CLOCK);
    SDIO_Init(hsd.Instance, hsd.Init);
  }

  void SD_LowLevel_Init() {
    uint32_t tempreg;

    // Enable GPIO clocks
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    GPIO_InitTypeDef  GPIO_InitStruct;

    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = 1;  // GPIO_NOPULL
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;

    #if DISABLED(STM32F1xx)
      GPIO_InitStruct.Alternate = GPIO_AF12_SDIO;
    #endif

    GPIO_InitStruct.Pin = GPIO_PIN_8 | GPIO_PIN_12;  // D0 & SCK
    HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

    #if PINS_EXIST(SDIO_D1, SDIO_D2, SDIO_D3)  // define D1-D3 only if have a four bit wide SDIO bus
      GPIO_InitStruct.Pin = GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11;  // D1-D3
      HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);
    #endif

    // Configure PD.02 CMD line
    GPIO_InitStruct.Pin = GPIO_PIN_2;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    // Setup DMA
    #ifdef STM32F1xx
      hdma_sdio.Init.Mode = DMA_NORMAL;
      hdma_sdio.Instance = DMA2_Channel4;
      HAL_NVIC_EnableIRQ(DMA2_Channel4_5_IRQn);
    #elif defined(STM32F4xx)
      hdma_sdio.Init.Mode = DMA_PFCTRL;
      hdma_sdio.Instance = DMA2_Stream3;
      hdma_sdio.Init.Channel = DMA_CHANNEL_4;
      hdma_sdio.Init.FIFOMode = DMA_FIFOMODE_ENABLE;
      hdma_sdio.Init.FIFOThreshold = DMA_FIFO_THRESHOLD_FULL;
      hdma_sdio.Init.MemBurst = DMA_MBURST_INC4;
      hdma_sdio.Init.PeriphBurst = DMA_PBURST_INC4;
      HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);
    #endif
    HAL_NVIC_EnableIRQ(SDIO_IRQn);
    hdma_sdio.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_sdio.Init.MemInc = DMA_MINC_ENABLE;
    hdma_sdio.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;
    hdma_sdio.Init.MemDataAlignment = DMA_MDATAALIGN_WORD;
    // Must outrank the FSMC TFT DMA (DMA_PRIORITY_HIGH, see tft/tft_fsmc.cpp), which
    // shares DMA2 on STM32F4. The SDIO FIFO is tiny and overruns when starved.
    hdma_sdio.Init.Priority = DMA_PRIORITY_VERY_HIGH;
    __HAL_LINKDMA(&hsd, hdmarx, hdma_sdio);
    __HAL_LINKDMA(&hsd, hdmatx, hdma_sdio);

    #ifdef STM32F1xx
      __HAL_RCC_SDIO_CLK_ENABLE();
      __HAL_RCC_DMA2_CLK_ENABLE();
      // F1 has no SDIO reset bit. Return the registers to their reset values so a re-mount starts clean.
      SDIO->POWER = 0; SDIO->CLKCR = 0; SDIO->ARG = 0; SDIO->CMD = 0;
      SDIO->DTIMER = 0; SDIO->DLEN = 0; SDIO->DCTRL = 0;
      SDIO->ICR = 0x00C007FFU; SDIO->MASK = 0;
      delay(2);
    #else
      __HAL_RCC_SDIO_FORCE_RESET();   delay(2);
      __HAL_RCC_SDIO_RELEASE_RESET(); delay(2);
      __HAL_RCC_SDIO_CLK_ENABLE();

      __HAL_RCC_DMA2_FORCE_RESET();   delay(2);
      __HAL_RCC_DMA2_RELEASE_RESET(); delay(2);
      __HAL_RCC_DMA2_CLK_ENABLE();
    #endif

    // Initialize the SDIO (with initial <400Khz Clock)
    tempreg = 0                   // Reset value
            | SDIO_CLKCR_CLKEN    // Clock enabled
            | SDIO_INIT_CLK_DIV;  // Clock Divider. Clock = 48000 / (118 + 2) = 400Khz
                                  // Keep the rest at 0 => HW_Flow Disabled, Rising Clock Edge, Disable CLK ByPass, Bus Width = 0, Power save Disable
    SDIO->CLKCR = tempreg;

    // Power up the SDIO
    SDIO_PowerState_ON(SDIO);
    hsd.Instance = SDIO;
  }

  bool SDIO_Init() {
    uint8_t retryCnt = SDIO_READ_RETRIES;

    bool status;
    hsd.Instance = SDIO;
    hsd.State = HAL_SD_STATE_RESET;

    // HAL_SD_InitCard applies hsd.Init once the card is identified, then sends
    // CMD16 at that clock. Left zeroed, ClockDiv 0 is 36MHz on STM32F1 and the
    // card's replies fail CRC, so set the transfer configuration first.
    hsd.Init.ClockEdge           = SDIO_CLOCK_EDGE_RISING;
    hsd.Init.ClockBypass         = SDIO_CLOCK_BYPASS_DISABLE;
    hsd.Init.ClockPowerSave      = SDIO_CLOCK_POWER_SAVE_DISABLE;
    hsd.Init.BusWide             = SDIO_BUS_WIDE_1B;
    hsd.Init.HardwareFlowControl = SDIO_HARDWARE_FLOW_CONTROL_DISABLE;
    hsd.Init.ClockDiv            = clock_to_divider(SDIO_CLOCK);

    SD_LowLevel_Init();

    uint8_t retry_Cnt = retryCnt;
    for (;;) {
      hal.watchdog_refresh();
      status = (bool) HAL_SD_Init(&hsd);
      if (!status) break;
      if (!--retry_Cnt) return false;   // return failing status if retries are exhausted
    }

    go_to_transfer_speed();

    hsd.Init.ClockPowerSave = SDIO_CLOCK_POWER_SAVE_ENABLE;
    hsd.Init.ClockDiv = 8;

    #if PINS_EXIST(SDIO_D1, SDIO_D2, SDIO_D3) // go to 4 bit wide mode if pins are defined
      retry_Cnt = retryCnt;
      for (;;) {
        hal.watchdog_refresh();
        if (!HAL_SD_ConfigWideBusOperation(&hsd, SDIO_BUS_WIDE_4B)) break;  // some cards are only 1 bit wide so a pass here is not required
        if (!--retry_Cnt) break;
      }
      if (!retry_Cnt) {  // wide bus failed, go back to one bit wide mode
        hsd.State = (HAL_SD_StateTypeDef) 0;  // HAL_SD_STATE_RESET
        SD_LowLevel_Init();
        retry_Cnt = retryCnt;
        for (;;) {
          hal.watchdog_refresh();
          status = (bool) HAL_SD_Init(&hsd);
          if (!status) break;
          if (!--retry_Cnt) return false;   // return failing status if retries are exhausted
        }
        go_to_transfer_speed();
      }
    #endif

    return true;
  }

  /**
   * @brief Read or Write a block
   * @details Read or Write a block with SDIO
   *
   * @param block The block index
   * @param src The data buffer source for a write
   * @param dst The data buffer destination for a read
   *
   * @return true on success
   */
  static bool SDIO_ReadWriteBlock_DMA(uint32_t block, const uint8_t *src, uint8_t *dst, const uint32_t count=1) {
    if (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER) return false;

    hal.watchdog_refresh();

    HAL_StatusTypeDef ret;
    if (src) {
      hdma_sdio.Init.Direction = DMA_MEMORY_TO_PERIPH;
      HAL_DMA_Init(&hdma_sdio);
      ret = HAL_SD_WriteBlocks_DMA(&hsd, (uint8_t*)src, block, count);
    }
    else {
      hdma_sdio.Init.Direction = DMA_PERIPH_TO_MEMORY;
      HAL_DMA_Init(&hdma_sdio);
      ret = HAL_SD_ReadBlocks_DMA(&hsd, (uint8_t*)dst, block, 1);
    }

    if (ret != HAL_OK) {
      HAL_DMA_Abort_IT(&hdma_sdio);
      HAL_DMA_DeInit(&hdma_sdio);
      return false;
    }

    MTimeout24 timeout(SD_TIMEOUT);
    // Wait the transfer
    while (hsd.State != HAL_SD_STATE_READY) {
      if (timeout.elapsed()) {
        HAL_DMA_Abort_IT(&hdma_sdio);
        HAL_DMA_DeInit(&hdma_sdio);
        return false;
      }
    }

    while (__HAL_DMA_GET_FLAG(&hdma_sdio, __HAL_DMA_GET_TC_FLAG_INDEX(&hdma_sdio)) != 0
        || __HAL_DMA_GET_FLAG(&hdma_sdio, __HAL_DMA_GET_TE_FLAG_INDEX(&hdma_sdio)) != 0) { /* nada */ }

    HAL_DMA_Abort_IT(&hdma_sdio);
    HAL_DMA_DeInit(&hdma_sdio);

    timeout.start(SD_TIMEOUT);
    while (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER) if (timeout.elapsed()) return false;

    // The HAL also sets State=READY when a transfer is aborted on error
    // (e.g., RX overrun, data CRC fail, data timeout). Without this check a
    // failed read is reported as success and the caller keeps stale buffer
    // contents. Report failure so the caller can retry.
    if (hsd.ErrorCode != HAL_SD_ERROR_NONE) return false;

    return true;
  }

#endif // !SDIO_FOR_STM32H7

/**
 * @brief Read a block
 * @details Read a block from media with SDIO
 *
 * @param block The block index
 * @param src The block buffer
 *
 * @return true on success
 */
bool SDIO_ReadBlock(uint32_t block, uint8_t *dst) {
  #ifdef SDIO_FOR_STM32H7

    return TERN1(SDIO_DEFERRED_WRITES, finishWrite())
      && waitForCard()
      && HAL_SD_ReadBlocks_DMA(&hsd, (uint8_t*)dst, block, 1) == HAL_OK
      && waitForTransfer(MTimeout24(SD_TIMEOUT));

  #else

    uint8_t retries = SDIO_READ_RETRIES;
    while (retries--) if (SDIO_ReadWriteBlock_DMA(block, nullptr, dst)) return true;
    return false;

  #endif
}

/**
 * @brief Write a block
 * @details Write a block to media with SDIO
 *
 * @param block The block index
 * @param src The block data
 *
 * @return true on success
 */
bool SDIO_WriteBlock(uint32_t block, const uint8_t *src) {
  #ifdef SDIO_DEFERRED_WRITES

    return SDIO_WriteBlocks(block, src, 1) && finishWrite();  // never deferred: the caller (the FAT cache) uses its buffer again at once

  #elif defined(SDIO_FOR_STM32H7)

    return waitForCard()
      && HAL_SD_WriteBlocks_DMA(&hsd, (uint8_t*)src, block, 1) == HAL_OK
      && waitForTransfer(MTimeout24(SD_WRITE_TIMEOUT));

  #else

    uint8_t retries = SDIO_READ_RETRIES;
    while (retries--) {
      if (SDIO_ReadWriteBlock_DMA(block, src, nullptr)) return true;
      delay(10);
    }
    return false;

  #endif
}

#if HAS_SD_WRITE_BLOCKS

// Write 'count' blocks in a row with one command
bool SDIO_WriteBlocks(uint32_t block, const uint8_t *src, uint32_t count) {
  #ifdef SDIO_FOR_STM32H7

    if (!waitForWrite()) return false;  // a deferred write before this one

    if (writeOpen && block == nextBlock) {
      if (!continueWrite(block, src, count)) return false;
    }
    else if (!finishWrite() || !waitForCard() || !openWrite(block, src, count))
      return false;

    nextBlock = block + count;
    writeTimeout.start(SD_WRITE_TIMEOUT);
    writePending = true;
    return deferWrites || finishWrite();

  #else

    uint8_t retries = SDIO_READ_RETRIES;
    while (retries--) {
      if (SDIO_ReadWriteBlock_DMA(block, src, nullptr, count)) return true;
      delay(10);
    }
    return false;

  #endif
}

#endif // HAS_SD_WRITE_BLOCKS

bool SDIO_IsReady() {
  return hsd.State == HAL_SD_STATE_READY;
}

uint32_t SDIO_GetCardSize() {
  return hsd.SdCard.LogBlockNbr; // Number of 512-byte blocks, as for the SPI driver
}

#endif // ONBOARD_SDIO
#endif // HAL_STM32
