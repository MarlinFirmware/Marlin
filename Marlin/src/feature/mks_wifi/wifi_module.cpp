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

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(MKS_WIFI_MODULE)

#include "mks_wifi_ui.h"
#include "wifiSerial.h"
#include "wifi_module.h"
#include "wifi_upload.h"

#if ENABLED(SPI_FLASH)
  #include "../../libs/W25Qxx.h"
#endif

#include "../../lcd/marlinui.h"

#include "../../MarlinCore.h"
#include "../../module/temperature.h"
#include "../../gcode/queue.h"
#include "../../gcode/gcode.h"
#include "../../sd/cardreader.h"
#include "../../module/planner.h"
#include "../../module/servo.h"

#if HAS_Z_SERVO_PROBE
  #include "../../module/probe.h"
#endif
#if DISABLED(EMERGENCY_PARSER)
  #include "../../module/motion.h"
#endif
#if ENABLED(POWER_LOSS_RECOVERY)
  #include "../../feature/powerloss.h"
#endif
#if ENABLED(PARK_HEAD_ON_PAUSE)
  #include "../../feature/pause.h"
#endif

#define WIFI_SET()        WRITE(WIFI_RESET_PIN, HIGH);
#define WIFI_RESET()      WRITE(WIFI_RESET_PIN, LOW);
#define WIFI_IO1_SET()    WRITE(WIFI_IO1_PIN, HIGH);
#define WIFI_IO1_RESET()  WRITE(WIFI_IO1_PIN, LOW);

uint8_t exploreDisk(const char * const path, const uint8_t recu_level, const bool with_longnames);

extern uint8_t commands_in_queue;
#if HAS_MKS_WIFI_UI
  extern uint8_t sel_id;
#endif
uint16_t getTickDiff(const uint16_t curTick, const uint16_t lastTick);

volatile SZ_USART_FIFO WifiRxFifo;

#define WAIT_ESP_TRANS_TIMEOUT_TICK 10500

int cfg_cloud_flag = 0;

#if HAS_MKS_WIFI_UI
  extern PRINT_TIME print_time;
#endif

char wifi_firm_ver[20] = { 0 };
#if ENABLED(MKS_WIFI_SHOW_MAC)
  char wifi_mac[18] = { 0 };        // "XX:XX:XX:XX:XX:XX", empty until the module reports it
#endif
WIFI_LIST wifi_list;
mks_wifi_settings_t mks_wifi;
WIFI_GCODE_BUFFER espGcodeFifo;
extern uint8_t pause_resum;

uint8_t wifi_connect_flg = 0;
extern volatile uint8_t get_temp_flag;

#define WIFI_MODE     2
#define WIFI_AP_MODE  3

int upload_result = 0;

uint32_t upload_time_sec = 0;
uint32_t upload_size = 0;

volatile WIFI_STATE wifi_link_state;
WIFI_PARA wifiPara;
IP_PARA ipPara;
CLOUD_PARA cloud_para;

char wifi_check_time = 0;

extern uint8_t gCurDir[100];

extern uint32_t wifi_loop_cycle;

volatile TRANSFER_STATE esp_state;

uint8_t left_to_send = 0;
uint8_t left_to_save[96] = { 0 };

volatile WIFI_DMA_RCV_FIFO wifiDmaRcvFifo;

volatile WIFI_TRANS_ERROR wifiTransError;

static uint8_t need_ok_later = 0; // Lines in espGcodeFifo whose ok is held back

extern volatile WIFI_STATE wifi_link_state;
extern WIFI_PARA wifiPara;
extern IP_PARA ipPara;
extern CLOUD_PARA cloud_para;

#if HAS_MKS_WIFI_UI
  extern bool once_flag, flash_preview_begin, default_preview_flg, gcode_preview_over;
#endif
#if ENABLED(SPI_FLASH)
  extern bool flash_dma_mode;
#endif

millis_t getWifiTick() { return millis(); }

millis_t getWifiTickDiff(const millis_t lastTick, const millis_t curTick) {
  return (TICK_CYCLE) * (lastTick <= curTick ? curTick - lastTick : 0xFFFFFFFFUL - lastTick + curTick);
}

void wifi_delay(const uint16_t n) {
  const millis_t start = getWifiTick();
  while (getWifiTickDiff(start, getWifiTick()) < millis_t(n))
    hal.watchdog_refresh();
}

void wifi_reset() {
  const millis_t start = getWifiTick();
  WIFI_RESET();
  while (getWifiTickDiff(start, getWifiTick()) < 500) { /* nada */ }
  WIFI_SET();
}

void mount_file_sys(const uint8_t disk_type) {
  switch (disk_type) {
    case FILE_SYS_SD: TERN_(HAS_MEDIA, card.mount()); break;
    case FILE_SYS_USB: break;
  }
}

#define ILLEGAL_CHAR_REPLACE '_' // 0x5F

/**
 * Append "~" and three characters worked out from the whole name (letter case ignored),
 * so that names shortened to the same leading characters are stored as different files.
 * The tag depends only on the name, so the same name always gives the same file.
 */
static void appendNameTag(char * const dst, const char *name) {
  uint32_t h = 2166136261UL;                              // FNV-1a
  while (const uint8_t c = *name++)
    h = (h ^ ((c < 'a' || c > 'z') ? c : c + ('A' - 'a'))) * 16777619UL;
  h %= 36UL * 36UL * 36UL;
  char tag[5] = { '~', 0, 0, 0, 0 };
  for (uint8_t n = 3; n; --n, h /= 36) {
    const uint8_t d = h % 36;
    tag[n] = d < 10 ? '0' + d : 'A' + d - 10;
  }
  strcat(dst, tag);
}

#if ENABLED(LONG_FILENAME_WRITE_SUPPORT)

  static bool removeIllegalChars(const char *unsanitizedName, char *sanitizedName) {
    const size_t maxLength = LONG_FILENAME_BYTES;
    const char * const fullName = unsanitizedName;
    uint8_t i = 0;
    const char *fileExtension = NULL;

    const char *dot = strrchr(unsanitizedName, '.');
    if (dot && dot != unsanitizedName) {
      fileExtension = dot;
    }

    size_t extensionLength = fileExtension ? strlen(fileExtension) : 0;
    const size_t nameMaxLength = maxLength - extensionLength - 1;  // Room for the name before its extension

    while (*unsanitizedName && unsanitizedName != fileExtension && i < nameMaxLength) {
      uint8_t c = *unsanitizedName++;
      if (c < 0x21 || c == 0x7F) {
        c = ILLEGAL_CHAR_REPLACE;
      }
      else {
        PGM_P illegalChars = PSTR("|<>^+=?/[];,*\"\\");
        while (const uint8_t illegalChar = pgm_read_byte(illegalChars++)) {
          if (c == illegalChar) {
            c = ILLEGAL_CHAR_REPLACE;
            break;
          }
        }
      }
      sanitizedName[i++] = c;
    }

    // Only a name with characters left over is cut, and gets a tag made from the whole name
    if (*unsanitizedName && unsanitizedName != fileExtension) {
      i = nameMaxLength - 4;
      sanitizedName[i] = '\0';
      appendNameTag(sanitizedName, fullName);
      i = strlen(sanitizedName);
    }

    if (fileExtension) {
      strncpy(sanitizedName + i, fileExtension, maxLength - i - 1);
      sanitizedName[maxLength - 1] = '\0';
    }
    else {
      sanitizedName[i] = '\0';
    }

    return sanitizedName[0] != '\0';
}

#else // !LONG_FILENAME_WRITE_SUPPORT

  static bool longName2DosName(const char *longName, char *dosName) {
    uint8_t i = SHORT_FILENAME_BYTES;
    while (i) dosName[--i] = '\0';

    // An 8.3 name keeps up to 8 characters before its extension.
    // A name that doesn't fit (longer, or with a dot inside) is cut to 4 characters
    // plus a tag made from the whole name, so different names give different files.
    const char * const fullName = longName,
               * const dot = strrchr(longName, '.');
    const size_t baseLen = dot ? size_t(dot - longName) : strlen(longName);
    const bool shorten = baseLen > 8 || memchr(longName, '.', baseLen);

    if (baseLen == 0) return false;

    // A firmware image keeps its extension so the bootloader can find it
    PGM_P const ext = (dot && !strcasecmp_P(dot, PSTR(".bin"))) ? PSTR(".BIN") : PSTR(".GCO");

    for (const char * const end = longName + baseLen; longName < end && i < (shorten ? 4 : 8); ++longName) {
      uint8_t c = *longName;

      // Replace illegal characters
      if (c < 0x21 || c == 0x7F || c == '.')   // Non-printable characters, and a dot inside the name
        c = ILLEGAL_CHAR_REPLACE;
      else {
        PGM_P p = PSTR("|<>^+=?/[];,*\"\\");
        while (const uint8_t b = pgm_read_byte(p++))
        if (b == c) c = ILLEGAL_CHAR_REPLACE;
      }

      dosName[i++] = (c < 'a' || c > 'z') ? (c) : (c + ('A' - 'a'));  // Uppercase required for 8.3 name
    }

    if (shorten) appendNameTag(dosName, fullName);
    if (dot || shorten) strcat_P(dosName, ext);

    return true;
}
#endif // !LONG_FILENAME_WRITE_SUPPORT

static bool sanitizeName(const char * const unsanitizedName, char * const sanitizedName) {
  #if ENABLED(LONG_FILENAME_WRITE_SUPPORT)
    return removeIllegalChars(unsanitizedName, sanitizedName);
  #else
    return longName2DosName((const char *)unsanitizedName, sanitizedName);
  #endif
}

#ifdef __STM32F1__

  #include <libmaple/timer.h>
  #include <libmaple/util.h>
  #include <libmaple/rcc.h>

  #include <boards.h>
  #include <wirish.h>

  #include <libmaple/dma.h>
  #include <libmaple/bitband.h>

  #include <libmaple/libmaple.h>
  #include <libmaple/gpio.h>
  #include <libmaple/usart.h>
  #include <libmaple/ring_buffer.h>

  void changeFlashMode(const bool dmaMode) {
    #if ENABLED(SPI_FLASH)
      if (flash_dma_mode != dmaMode) {
        flash_dma_mode = dmaMode;
        if (!flash_dma_mode) {
          dma_disable(WIFI_DMA_DEV, WIFI_DMA_CH);
          dma_clear_isr_bits(DMA1, DMA_CH4);   // SPI2 RX shares DMA1 with the WiFi USART
        }
      }
    #else
      UNUSED(dmaMode);  // No SPI flash to share the bus with
    #endif
  }

  static int storeRcvData(volatile uint8_t *bufToCpy, int32_t len) {
    unsigned char tmpW = wifiDmaRcvFifo.write_cur;
    if (len > UDISKBUFLEN) return 0;
    if (wifiDmaRcvFifo.state[tmpW] == udisk_buf_empty) {
      memcpy((unsigned char *) wifiDmaRcvFifo.bufferAddr[tmpW], (uint8_t *)bufToCpy, len);
      wifiDmaRcvFifo.state[tmpW] = udisk_buf_full;
      wifiDmaRcvFifo.write_cur = (tmpW + 1) % TRANS_RCV_FIFO_BLOCK_NUM;
      return 1;
    }
    return 0;
  }

  static void esp_dma_pre() {
    dma_channel_reg_map *channel_regs = dma_tube_regs(WIFI_DMA_DEV, WIFI_DMA_CH);

    CBI32(channel_regs->CCR, 0);
    channel_regs->CMAR = (uint32_t)WIFISERIAL.usart_device->rb->buf;
    channel_regs->CNDTR = 0x0000;
    channel_regs->CNDTR = UART_RX_BUFFER_SIZE;
    WIFI_DMA_DEV->regs->IFCR = WIFI_DMA_IFCR_MASK;
    SBI32(channel_regs->CCR, 0);
  }

  static void wifi_dma_irq_handle() {
    uint8 status_bits = dma_get_isr_bits(WIFI_DMA_DEV, WIFI_DMA_CH);
    dma_clear_isr_bits(WIFI_DMA_DEV, WIFI_DMA_CH);
    if (status_bits & 0x8) {
      // DMA transmit Error
    }
    else if (status_bits & 0x2) {
      // DMA transmit complete
      if (esp_state == TRANSFER_IDLE)
        esp_state = TRANSFERRING;

      if (storeRcvData(WIFISERIAL.usart_device->rb->buf, UART_RX_BUFFER_SIZE)) {
        esp_dma_pre();
        if (wifiTransError.flag != 0x1)
          WIFI_IO1_RESET();
      }
      else {
        WIFI_IO1_SET();
        esp_state = TRANSFER_STORE;
      }
    }
    else if (status_bits & 0x4) {
      // DMA transmit half
      WIFI_IO1_SET();
    }
  }

  static void wifi_usart_dma_init() {
    dma_init(WIFI_DMA_DEV);
    uint32_t flags = ( DMA_MINC_MODE | DMA_TRNS_CMPLT | DMA_HALF_TRNS | DMA_TRNS_ERR);
    dma_xfer_size dma_bit_size = DMA_SIZE_8BITS;
    dma_setup_transfer(WIFI_DMA_DEV, WIFI_DMA_CH, &WIFI_USART_BASE->DR, dma_bit_size,
               (volatile void*)WIFISERIAL.usart_device->rb->buf, dma_bit_size, flags);// Transmit buffer DMA
    dma_set_priority(WIFI_DMA_DEV, WIFI_DMA_CH, DMA_PRIORITY_LOW);
    dma_attach_interrupt(WIFI_DMA_DEV, WIFI_DMA_CH, &wifi_dma_irq_handle);

    dma_clear_isr_bits(WIFI_DMA_DEV, WIFI_DMA_CH);
    dma_set_num_transfers(WIFI_DMA_DEV, WIFI_DMA_CH, UART_RX_BUFFER_SIZE);

    bb_peri_set_bit(&WIFI_USART_BASE->CR3, USART_CR3_DMAR_BIT, 1);
    dma_enable(WIFI_DMA_DEV, WIFI_DMA_CH);   // enable transmit

    for (uint8_t i = 0; i < TRANS_RCV_FIFO_BLOCK_NUM; i++) {
      wifiDmaRcvFifo.bufferAddr[i] = &MKSW_DMA_BUF[1024 * i];
      wifiDmaRcvFifo.state[i] = udisk_buf_empty;
    }

    memset(wifiDmaRcvFifo.bufferAddr[0], 0, 1024 * TRANS_RCV_FIFO_BLOCK_NUM);
    wifiDmaRcvFifo.read_cur = 0;
    wifiDmaRcvFifo.write_cur = 0;
  }

  void esp_port_begin(uint8_t interrupt) {
    WifiRxFifo.uart_read_point = 0;
    WifiRxFifo.uart_write_point = 0;
    #if ENABLED(MKS_WIFI_MODULE)
      if (interrupt) {
        WIFISERIAL.end();
        for (uint16_t i = 0; i < 65535; i++) hal.watchdog_refresh();
        WIFISERIAL.begin(WIFI_BAUDRATE);
        MTimeout(1000).run([]{ hal.watchdog_refresh(); });
      }
      else {
        WIFISERIAL.end();
        WIFISERIAL.usart_device->regs->CR1 &= ~USART_CR1_RXNEIE;
        WIFISERIAL.begin(WIFI_UPLOAD_BAUDRATE);
        wifi_usart_dma_init();
      }
    #endif
  }

#else // !__STM32F1__

  DMA_HandleTypeDef wifiUsartDMArx;

  void changeFlashMode(const bool dmaMode) {
    #if ENABLED(SPI_FLASH)
      flash_dma_mode = dmaMode;
    #else
      UNUSED(dmaMode);  // No SPI flash to share the bus with
    #endif
  }

  #ifdef STM32F1xx

    HAL_StatusTypeDef HAL_DMA_PollForTransferCustomize(DMA_HandleTypeDef *hdma, uint32_t CompleteLevel, uint32_t Timeout) {
      uint32_t temp;
      uint32_t tickstart = 0U;

      if (HAL_DMA_STATE_BUSY != hdma->State) {              // No transfer ongoing
        hdma->ErrorCode = HAL_DMA_ERROR_NO_XFER;
        __HAL_UNLOCK(hdma);
        return HAL_ERROR;
      }

      // Polling mode not supported in circular mode
      if (RESET != (hdma->Instance->CCR & DMA_CCR_CIRC)) {
        hdma->ErrorCode = HAL_DMA_ERROR_NOT_SUPPORTED;
        return HAL_ERROR;
      }

      // Get the level transfer complete flag
      temp = (CompleteLevel == HAL_DMA_FULL_TRANSFER
        ? __HAL_DMA_GET_TC_FLAG_INDEX(hdma)                 // Transfer Complete flag
        : __HAL_DMA_GET_HT_FLAG_INDEX(hdma)                 // Half Transfer Complete flag
      );

      // Get tick
      tickstart = HAL_GetTick();

      while (__HAL_DMA_GET_FLAG(hdma, temp) == RESET) {
        if ((__HAL_DMA_GET_FLAG(hdma, __HAL_DMA_GET_HT_FLAG_INDEX(hdma)) != RESET)) {
          __HAL_DMA_CLEAR_FLAG(hdma, __HAL_DMA_GET_HT_FLAG_INDEX(hdma));  // Clear the half transfer complete flag
          WIFI_IO1_SET();
        }

        if ((__HAL_DMA_GET_FLAG(hdma, __HAL_DMA_GET_TE_FLAG_INDEX(hdma)) != RESET)) {
          /**
           * When a DMA transfer error occurs
           * A hardware clear of its EN bits is performed
           * Clear all flags
           */
          hdma->DmaBaseAddress->IFCR = (DMA_ISR_GIF1 << hdma->ChannelIndex);

          SET_BIT(hdma->ErrorCode, HAL_DMA_ERROR_TE);       // Update error code
          hdma->State = HAL_DMA_STATE_READY;                // Change the DMA state
          __HAL_UNLOCK(hdma);                               // Process Unlocked
          return HAL_ERROR;
        }

        // Check for the Timeout
        if (Timeout != HAL_MAX_DELAY && (!Timeout || (HAL_GetTick() - tickstart) > Timeout)) {
          SET_BIT(hdma->ErrorCode, HAL_DMA_ERROR_TIMEOUT);  // Update error code
          hdma->State = HAL_DMA_STATE_READY;                // Change the DMA state
          __HAL_UNLOCK(hdma);                               // Process Unlocked
          return HAL_ERROR;
        }
      }

      if (CompleteLevel == HAL_DMA_FULL_TRANSFER) {
        // Clear the transfer complete flag
        __HAL_DMA_CLEAR_FLAG(hdma, __HAL_DMA_GET_TC_FLAG_INDEX(hdma));

        /* The selected Channelx EN bit is cleared (DMA is disabled and
           all transfers are complete) */
        hdma->State = HAL_DMA_STATE_READY;
      }
      else
        __HAL_DMA_CLEAR_FLAG(hdma, __HAL_DMA_GET_HT_FLAG_INDEX(hdma));  // Clear the half transfer complete flag

      __HAL_UNLOCK(hdma);   // Process unlocked

      return HAL_OK;
    }

  #else // !STM32F1xx

    typedef struct {
      __IO uint32_t ISR;   //!< DMA interrupt status register
      __IO uint32_t Reserved0;
      __IO uint32_t IFCR;  //!< DMA interrupt flag clear register
    } MYDMA_Base_Registers;

    HAL_StatusTypeDef HAL_DMA_PollForTransferCustomize(DMA_HandleTypeDef *hdma, HAL_DMA_LevelCompleteTypeDef CompleteLevel, uint32_t Timeout) {
      HAL_StatusTypeDef status = HAL_OK;
      uint32_t mask_cpltlevel;
      uint32_t tickstart = HAL_GetTick();
      uint32_t tmpisr;

      MYDMA_Base_Registers *regs;                               // Calculate DMA base and stream number

      if (HAL_DMA_STATE_BUSY != hdma->State) {                  // No transfer ongoing
        hdma->ErrorCode = HAL_DMA_ERROR_NO_XFER;
        __HAL_UNLOCK(hdma);
        return HAL_ERROR;
      }

      // Polling mode not supported in circular mode and double buffering mode
      if ((((DMA_Stream_TypeDef *)hdma->Instance)->CR & DMA_SxCR_CIRC) != RESET) {
        hdma->ErrorCode = HAL_DMA_ERROR_NOT_SUPPORTED;
        return HAL_ERROR;
      }

      // Get the level transfer complete flag
      mask_cpltlevel = (CompleteLevel == HAL_DMA_FULL_TRANSFER
        ? DMA_FLAG_TCIF0_4 << hdma->StreamIndex                 // Transfer Complete flag
        : DMA_FLAG_HTIF0_4 << hdma->StreamIndex                 // Half Transfer Complete flag
      );

      regs = (MYDMA_Base_Registers *)hdma->StreamBaseAddress;
      tmpisr = regs->ISR;

      while (((tmpisr & mask_cpltlevel) == RESET) && ((hdma->ErrorCode & HAL_DMA_ERROR_TE) == RESET)) {
        // Check for the Timeout (Not applicable in circular mode)
        if (Timeout != HAL_MAX_DELAY) {
          if (!Timeout || (HAL_GetTick() - tickstart) > Timeout) {
            hdma->ErrorCode = HAL_DMA_ERROR_TIMEOUT;            // Update error code
            __HAL_UNLOCK(hdma);                                 // Process Unlocked
            hdma->State = HAL_DMA_STATE_READY;                  // Change the DMA state
            return HAL_TIMEOUT;
          }
        }

        tmpisr = regs->ISR;                                     // Get the ISR register value

        if ((tmpisr & (DMA_FLAG_HTIF0_4 << hdma->StreamIndex)) != RESET) {
          regs->IFCR = DMA_FLAG_HTIF0_4 << hdma->StreamIndex;   // Clear the Direct Mode error flag
          WIFI_IO1_SET();
        }

        if ((tmpisr & (DMA_FLAG_TEIF0_4 << hdma->StreamIndex)) != RESET) {
          hdma->ErrorCode |= HAL_DMA_ERROR_TE;                  // Update error code
          regs->IFCR = DMA_FLAG_TEIF0_4 << hdma->StreamIndex;   // Clear the transfer error flag
        }

        if ((tmpisr & (DMA_FLAG_FEIF0_4 << hdma->StreamIndex)) != RESET) {
          hdma->ErrorCode |= HAL_DMA_ERROR_FE;                  // Update error code
          regs->IFCR = DMA_FLAG_FEIF0_4 << hdma->StreamIndex;   // Clear the FIFO error flag
        }

        if ((tmpisr & (DMA_FLAG_DMEIF0_4 << hdma->StreamIndex)) != RESET) {
          hdma->ErrorCode |= HAL_DMA_ERROR_DME;                 // Update error code
          regs->IFCR = DMA_FLAG_DMEIF0_4 << hdma->StreamIndex;  // Clear the Direct Mode error flag
        }
      }

      if (hdma->ErrorCode != HAL_DMA_ERROR_NONE && (hdma->ErrorCode & HAL_DMA_ERROR_TE) != RESET) {
        HAL_DMA_Abort(hdma);
        regs->IFCR = (DMA_FLAG_HTIF0_4 | DMA_FLAG_TCIF0_4) << hdma->StreamIndex;  // Clear the half transfer and transfer complete flags
        __HAL_UNLOCK(hdma);                                     // Process Unlocked
        hdma->State= HAL_DMA_STATE_READY;                       // Change the DMA state
        return HAL_ERROR;
      }

      // Get the level transfer complete flag
      if (CompleteLevel == HAL_DMA_FULL_TRANSFER) {
        regs->IFCR = (DMA_FLAG_HTIF0_4 | DMA_FLAG_TCIF0_4) << hdma->StreamIndex;  // Clear the half transfer and transfer complete flags
        __HAL_UNLOCK(hdma);                                     // Process Unlocked
        hdma->State = HAL_DMA_STATE_READY;
      }
      else
        regs->IFCR = (DMA_FLAG_HTIF0_4) << hdma->StreamIndex;   // Clear the half transfer and transfer complete flags

      return status;
    }
  #endif

  static void dmaTransmitBegin() {
    wifiUsartDMArx.Init.MemInc = DMA_MINC_ENABLE;
    if (HAL_DMA_Init((DMA_HandleTypeDef *)&wifiUsartDMArx) != HAL_OK)
      Error_Handler();

    if (HAL_DMA_Start(&wifiUsartDMArx, (uint32_t)&(WIFI_USART->WIFI_USART_RX_REG), (uint32_t)WIFISERIAL.wifiRxBuf, UART_RX_BUFFER_SIZE))
      Error_Handler();

    WIFI_USART->CR1 |= USART_CR1_UE;

    SET_BIT(WIFI_USART->CR3, USART_CR3_DMAR);
    WIFI_IO1_RESET();
  }

  static int storeRcvData(volatile uint8_t *bufToCpy, int32_t len) {
    unsigned char tmpW = wifiDmaRcvFifo.write_cur;

    if (len > UDISKBUFLEN) return 0;

    if (wifiDmaRcvFifo.state[tmpW] == udisk_buf_empty) {
      const int timeOut = 2000; // millisecond
      dmaTransmitBegin();
      if (HAL_DMA_PollForTransferCustomize(&wifiUsartDMArx, HAL_DMA_FULL_TRANSFER, timeOut) == HAL_OK) {
        memcpy((unsigned char *) wifiDmaRcvFifo.bufferAddr[tmpW], (uint8_t *)bufToCpy, len);
        wifiDmaRcvFifo.state[tmpW] = udisk_buf_full;
        wifiDmaRcvFifo.write_cur = (tmpW + 1) % TRANS_RCV_FIFO_BLOCK_NUM;
        return 1;
      }
    }
    return 0;
  }

  static void wifi_usart_dma_init() {
    WIFI_DMA_CLK_ENABLE();
    wifiUsartDMArx.Instance = WIFI_DMA_INSTANCE;
    #ifdef STM32H7xx
      wifiUsartDMArx.Init.Request = WIFI_DMA_REQUEST;
    #elif !defined(STM32F1xx)
      wifiUsartDMArx.Init.Channel = WIFI_DMA_REQUEST;
    #endif
    wifiUsartDMArx.Init.Direction = DMA_PERIPH_TO_MEMORY;
    wifiUsartDMArx.Init.PeriphInc = DMA_PINC_DISABLE;
    wifiUsartDMArx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    wifiUsartDMArx.Init.MemDataAlignment = DMA_PDATAALIGN_BYTE;
    wifiUsartDMArx.Init.Mode = DMA_NORMAL;
    #if defined(STM32F4xx) || defined(STM32H7xx)
      wifiUsartDMArx.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    #endif
    wifiUsartDMArx.Init.MemInc = DMA_MINC_ENABLE;
    if (HAL_DMA_Init((DMA_HandleTypeDef *)&wifiUsartDMArx) != HAL_OK)
      Error_Handler();

    if (HAL_DMA_Start(&wifiUsartDMArx, (uint32_t)&(WIFI_USART->WIFI_USART_RX_REG), (uint32_t)WIFISERIAL.wifiRxBuf, UART_RX_BUFFER_SIZE))
      Error_Handler();

    WIFI_USART->CR1 |= USART_CR1_UE;

    SET_BIT(WIFI_USART->CR3, USART_CR3_DMAR);   // Enable Rx DMA Request

    for (uint8_t i = 0; i < TRANS_RCV_FIFO_BLOCK_NUM; i++) {
      wifiDmaRcvFifo.bufferAddr[i] = &MKSW_DMA_BUF[1024 * i];
      wifiDmaRcvFifo.state[i] = udisk_buf_empty;
    }

    memset(wifiDmaRcvFifo.bufferAddr[0], 0, 1024 * TRANS_RCV_FIFO_BLOCK_NUM);
    wifiDmaRcvFifo.read_cur = 0;
    wifiDmaRcvFifo.write_cur = 0;
  }

  void esp_port_begin(uint8_t interrupt) {
    WifiRxFifo.uart_read_point = 0;
    WifiRxFifo.uart_write_point = 0;

    #if ENABLED(MKS_WIFI_MODULE)
      if (interrupt) {
        WIFISERIAL.end();
        for (uint16_t i = 0; i < 65535; i++) hal.watchdog_refresh();
        WIFISERIAL.begin(WIFI_BAUDRATE);
        MTimeout(1000).run([]{ hal.watchdog_refresh(); });
      }
      else {
        WIFISERIAL.end();
        WIFI_USART->CR1 &= ~USART_CR1_RXNEIE;
        WIFISERIAL.begin(WIFI_UPLOAD_BAUDRATE);
        wifi_usart_dma_init();
      }
    #endif
  }

#endif // !__STM32F1__

#if ENABLED(MKS_WIFI_MODULE)

  int raw_send_to_wifi(uint8_t * const buf, const int len) {
    if (buf == nullptr || len <= 0) return 0;
    for (int i = 0; i < len; i++) WIFISERIAL.write(*(buf + i));
    return len;
  }

#endif

void wifi_ret_ack() {}

uint8_t buf_to_wifi[256];
int index_to_wifi = 0;
#if WIFI_SERIAL_RUNTIME_HOOK
  static bool wifi_reply_capture = false;
#endif
int package_to_wifi(WIFI_RET_TYPE type, uint8_t *buf, int len) {
  uint8_t wifi_ret_head = 0xA5;
  uint8_t wifi_ret_tail = 0xFC;

  if (type == WIFI_PARA_SET) {
    int data_offset = 4,
        apLen = strlen((const char *)MKSW_WIFI_NAME),
        keyLen = strlen((const char *)MKSW_WIFI_KEY);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;

    buf_to_wifi[data_offset] = MKSW_MODE_SEL;
    buf_to_wifi[data_offset + 1]  = apLen;
    memcpy(&buf_to_wifi[data_offset + 2], (const char *)MKSW_WIFI_NAME, apLen);
    buf_to_wifi[data_offset + apLen + 2]  = keyLen;
    memcpy(&buf_to_wifi[data_offset + apLen + 3], (const char *)MKSW_WIFI_KEY, keyLen);
    buf_to_wifi[data_offset + apLen + keyLen + 3] = wifi_ret_tail;

    index_to_wifi = apLen + keyLen + 3;

    buf_to_wifi[0] = wifi_ret_head;
    buf_to_wifi[1] = type;
    buf_to_wifi[2] = index_to_wifi & 0xFF;
    buf_to_wifi[3] = (index_to_wifi >> 8) & 0xFF;

    raw_send_to_wifi(buf_to_wifi, 5 + index_to_wifi);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;
  }
  else if (type == WIFI_TRANS_INF) {
    if (len > (int)(sizeof(buf_to_wifi) - index_to_wifi - 5)) {
      ZERO(buf_to_wifi);
      index_to_wifi = 0;
      return 0;
    }

    if (len > 0) {
      memcpy(&buf_to_wifi[4 + index_to_wifi], buf, len);
      index_to_wifi += len;

      if (index_to_wifi < 1)
        return 0;

      if (buf_to_wifi[index_to_wifi + 3] == '\n') {
        // Mask status chatter; captured host replies may legitimately start with "X:".
        if ( ((buf_to_wifi[4] == 'w') && (buf_to_wifi[5] == 'a') && (buf_to_wifi[6] == 'i') && (buf_to_wifi[7] == 't'))
          || ((buf_to_wifi[4] == 'b') && (buf_to_wifi[5] == 'u') && (buf_to_wifi[6] == 's') && (buf_to_wifi[7] == 'y'))
          || ((buf_to_wifi[4] == 'X') && (buf_to_wifi[5] == ':')
              #if WIFI_SERIAL_RUNTIME_HOOK
                && !wifi_reply_capture
              #endif
             )
        ) {
          ZERO(buf_to_wifi);
          index_to_wifi = 0;
          return 0;
        }

        buf_to_wifi[0] = wifi_ret_head;
        buf_to_wifi[1] = type;
        buf_to_wifi[2] = index_to_wifi & 0xFF;
        buf_to_wifi[3] = (index_to_wifi >> 8) & 0xFF;
        buf_to_wifi[4 + index_to_wifi] = wifi_ret_tail;

        raw_send_to_wifi(buf_to_wifi, 5 + index_to_wifi);

        ZERO(buf_to_wifi);
        index_to_wifi = 0;
      }
    }
  }
  else if (type == WIFI_EXCEP_INF) {
    ZERO(buf_to_wifi);

    buf_to_wifi[0] = wifi_ret_head;
    buf_to_wifi[1] = type;
    buf_to_wifi[2] = 1;
    buf_to_wifi[3] = 0;
    buf_to_wifi[4] = *buf;
    buf_to_wifi[5] = wifi_ret_tail;

    raw_send_to_wifi(buf_to_wifi, 6);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;
  }
  else if (type == WIFI_CLOUD_CFG) {
    int data_offset = 4;
    int urlLen = strlen((const char *)MKSW_CLOUD_HOSTURL);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;

    buf_to_wifi[data_offset] = MKSW_CLOUD_ENABLE ? 0x0A : 0x05;
    buf_to_wifi[data_offset + 1]  = urlLen;
    memcpy(&buf_to_wifi[data_offset + 2], (const char *)MKSW_CLOUD_HOSTURL, urlLen);
    buf_to_wifi[data_offset + urlLen + 2] = MKSW_CLOUD_PORT & 0xFF;
    buf_to_wifi[data_offset + urlLen + 3] = (MKSW_CLOUD_PORT >> 8) & 0xFF;
    buf_to_wifi[data_offset + urlLen + 4] = wifi_ret_tail;

    index_to_wifi = urlLen + 4;

    buf_to_wifi[0] = wifi_ret_head;
    buf_to_wifi[1] = type;
    buf_to_wifi[2] = index_to_wifi & 0xFF;
    buf_to_wifi[3] = (index_to_wifi >> 8) & 0xFF;

    raw_send_to_wifi(buf_to_wifi, 5 + index_to_wifi);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;
  }
  else if (type == WIFI_CLOUD_UNBIND) {
    ZERO(buf_to_wifi);

    buf_to_wifi[0] = wifi_ret_head;
    buf_to_wifi[1] = type;
    buf_to_wifi[2] = 0;
    buf_to_wifi[3] = 0;
    buf_to_wifi[4] = wifi_ret_tail;

    raw_send_to_wifi(buf_to_wifi, 5);

    ZERO(buf_to_wifi);
    index_to_wifi = 0;
  }
  return 1;
}

int send_to_wifi(uint8_t * const buf, const int len) { return package_to_wifi(WIFI_TRANS_INF, buf, len); }

/**
 * Tell the module how a file transfer is going, so it can answer its client.
 * MKS modules take 1 as a failed transfer and 2 as a saved file. 3 says that the
 * transfer has started and that one of the other two will follow.
 */
enum UploadNote : uint8_t { UPLOAD_FAILED = 1, UPLOAD_SAVED = 2, UPLOAD_STARTED = 3 };
static void send_upload_note(const UploadNote note) {
  uint8_t code = note;
  package_to_wifi(WIFI_EXCEP_INF, &code, 1);
}
int print_to_wifi(const char * const buf) { return package_to_wifi(WIFI_TRANS_INF, (uint8_t*)buf, strlen(buf)); }

inline void send_ok_to_wifi() { print_to_wifi("ok\r\n"); }

#if WIFI_SERIAL_RUNTIME_HOOK
  static bool wifi_reply_line_open = false;

  static void wifi_serial_write_hook(void *, const uint8_t c) {
    if (!wifi_reply_capture) return;
    package_to_wifi(WIFI_TRANS_INF, (uint8_t *)&c, 1);
    wifi_reply_line_open = c != '\n';
  }

  static void wifi_serial_end_of_message_hook(void *) {
    if (wifi_reply_capture && wifi_reply_line_open)
      print_to_wifi("\r\n");
    wifi_reply_line_open = false;
  }

  void mks_wifi_set_reply_capture(const bool enable) {
    if (!enable && wifi_reply_capture && wifi_reply_line_open)
      print_to_wifi("\r\n");
    wifi_reply_capture = enable;
    wifi_reply_line_open = false;
    MYSERIAL1.setSuppressOutput(enable);
  }
#endif

void set_cur_file_sys(int fileType) { MKSW_FILESYS_TYPE = fileType; }

void get_file_list(const char * const path, const bool with_longnames) {
  if (!path) return;

  if (MKSW_FILESYS_TYPE == FILE_SYS_SD) {
    TERN_(HAS_MEDIA, card.mount());
  }
  else if (MKSW_FILESYS_TYPE == FILE_SYS_USB) {
    // udisk
  }
  exploreDisk(path, 0, with_longnames);
}

char wait_ip_back_flag = 0;

// The longest file name accepted from the host, before it is cut to fit the media.
// A first frame gives the name length in one byte, so 255 takes any name.
#ifndef ESP_FILE_NAME_MAX
  #define ESP_FILE_NAME_MAX 255
#endif

// The longest name the media can hold for an uploaded file
#define UPLOAD_NAME_BYTES TERN(LONG_FILENAME_WRITE_SUPPORT, LONG_FILENAME_BYTES, SHORT_FILENAME_BYTES)

static MString<ESP_FILE_NAME_MAX> saveFileName;       // The upload's name as sent by the host
static MString<UPLOAD_NAME_BYTES - 1> saveFilePath;   // The name it is stored under

typedef struct {
  int write_index;
  uint8_t fileTransfer;
  uint32_t fileLen;
  uint32_t tick_begin;
  uint32_t tick_end;
} FILE_WRITER;

FILE_WRITER file_writer;

int32_t lastFragment = 0;

static MediaFile upload_file, *upload_curDir;
static filepos_t pos;

int write_to_file(char *buf, int len) {
  int i;
  int res = 0;

  for (i = 0; i < len; i++) {
    MKSW_FILE_BUF[file_writer.write_index++] = buf[i];
    if (file_writer.write_index >= MKSW_FILE_BUF_SIZE) {
      res = upload_file.write(MKSW_FILE_BUF, file_writer.write_index);

      if (res == -1) {
        upload_file.close();
        const char * const fname = card.diveToFile(false, upload_curDir, &saveFilePath);

        if (upload_file.open(upload_curDir, fname, O_WRITE)) {
          upload_file.setpos(&pos);
          res = upload_file.write(MKSW_FILE_BUF, file_writer.write_index);
        }
      }

      if (res == -1) return -1;

      upload_file.getpos(&pos);
      file_writer.write_index = 0;
    }
  }

  if (res == -1) {
    ZERO(MKSW_FILE_BUF);
    file_writer.write_index = 0;
    return -1;
  }

  return 0;
}

#define ESP_PROTOC_HEAD         (uint8_t)0xA5
#define ESP_PROTOC_TAIL         (uint8_t)0xFC

#define ESP_TYPE_NET            (uint8_t)0x0
#define ESP_TYPE_GCODE          (uint8_t)0x1
#define ESP_TYPE_FILE_FIRST     (uint8_t)0x2
#define ESP_TYPE_FILE_FRAGMENT  (uint8_t)0x3

#define ESP_TYPE_WIFI_LIST      (uint8_t)0x4

uint8_t esp_msg_buf[UART_RX_BUFFER_SIZE] = { 0 };
uint16_t esp_msg_index = 0;

typedef struct {
  uint8_t head;
  uint8_t type;
  uint16_t dataLen;
  uint8_t *data;
  uint8_t tail;
} ESP_PROTOC_FRAME;

static int cut_msg_head(uint8_t * const msg, const uint16_t msgLen, uint16_t cutLen) {
  if (msgLen < cutLen) return 0;

  else if (msgLen == cutLen) {
    memset(msg, 0, msgLen);
    return 0;
  }

  for (int i = 0; i < (msgLen - cutLen); i++)
    msg[i] = msg[cutLen + i];

  memset(&msg[msgLen - cutLen], 0, cutLen);

  return msgLen - cutLen;
}

uint8_t exploreDisk(const char * const path, const uint8_t recu_level, const bool with_longnames) {
  char Fstream[200];

  if (!path) return 0;

  const int16_t fileCnt = card.get_num_items();

  for (int16_t i = 0; i < fileCnt; i++) {
    card.selectFileByIndexSorted(i);

    ZERO(Fstream);
    strcpy(Fstream, card.filename);

    if (card.flag.filenameIsDir && recu_level <= 10)
      strcat_P(Fstream, PSTR(".DIR"));

    strcat_P(Fstream, PSTR(" 0")); // report 0 file size

    if (with_longnames) {
      strcat_P(Fstream, PSTR(" "));
      strcat_P(Fstream, card.longest_filename());
    }

    strcat_P(Fstream, PSTR("\r\n"));
    print_to_wifi(Fstream);
  }

  return fileCnt;
}

static void wifi_gcode_exec(uint8_t * const cmd_line) {
  char tempBuf[100] = { '\0' };
  int cmd_value;
  volatile int print_rate;

  // Only accept commands with a linefeed
  char * const lfStr = strchr((char *)cmd_line, '\n');
  if (!lfStr) return;

  // Only accept commands with G, M, or T somewhere
  const char * const gStr = strchr((char *)cmd_line, 'G');
  const char * const mStr = strchr((char *)cmd_line, 'M');
  const char * const tStr = strchr((char *)cmd_line, 'T');
  if (!(gStr || mStr || tStr)) return;

  // Replace the linefeed with nul terminator
  *lfStr = '\0';

  // Terminate on the first cr, if any
  char * const crStr = strchr((char *)cmd_line, '\r');
  if (crStr) *crStr = '\0';

  // Terminate on the checksum marker, if any
  char * const aStr = strchr((char *)cmd_line, '*');
  if (aStr) *aStr = '\0';

  // Handle some M commands here
  if (mStr) {
    MKSW_SYNC_PRINT_STATE();
    cmd_value = atoi(mStr + 1);
    char * const spStr = strchr(mStr, ' ');

    switch (cmd_value) {

      case 20: // M20: Print SD / µdisk file
        file_writer.fileTransfer = 0;
        if (MKSW_PRINT_STATE == IDLE) {
          int index = 0;
          if (spStr == nullptr) {
            MKSW_FILESYS_TYPE = FILE_SYS_SD;
            print_to_wifi(STR_BEGIN_FILE_LIST "\r\n");
            get_file_list("0:/", false);
            print_to_wifi(STR_END_FILE_LIST "\r\n");
            send_ok_to_wifi();
            break;
          }

          while (spStr[index] == ' ') index++;

          if (MKSW_WIFI_TYPE == ESP_WIFI) {
            char * const path = tempBuf;
            if (strlen(&spStr[index]) < 80) {
              print_to_wifi(STR_BEGIN_FILE_LIST "\r\n");

              if (strncmp(&spStr[index], "1:", 2) == 0)
                MKSW_FILESYS_TYPE = FILE_SYS_SD;
              else if (strncmp(&spStr[index], "0:", 2) == 0)
                MKSW_FILESYS_TYPE = FILE_SYS_USB;

              strcpy(path, &spStr[index]);
              const bool with_longnames = strchr(mStr, 'L') != nullptr;
              get_file_list(path, with_longnames);
              print_to_wifi(STR_END_FILE_LIST "\r\n");
            }
            send_ok_to_wifi();
          }
        }
        break;

      case 21: send_ok_to_wifi(); break;            // Init SD card

      case 23:
        // Select the file
        if (spStr && MKSW_PRINT_STATE == IDLE) {
          int index = 0;
          while (spStr[index] == ' ') index++;

          if (strstr_P(&spStr[index], PSTR(".g")) || strstr_P(&spStr[index], PSTR(".G"))
            || TERN0(BINARY_GCODE, strstr_P(&spStr[index], PSTR(".bgc")) || strstr_P(&spStr[index], PSTR(".BGC")))
          ) {
            if (strlen(&spStr[index]) < 80) {
              ZERO(MKSW_SEL_FILE);
              ZERO(MKSW_SEL_LONGNAME);
              uint8_t has_path_selected = 0;

              if (MKSW_WIFI_TYPE == ESP_WIFI) {
                if (strncmp_P(&spStr[index], PSTR("1:"), 2) == 0) {
                  MKSW_FILESYS_TYPE = FILE_SYS_SD;
                  has_path_selected = 1;
                }
                else if (strncmp_P(&spStr[index], PSTR("0:"), 2) == 0) {
                  MKSW_FILESYS_TYPE = FILE_SYS_USB;
                  has_path_selected = 1;
                }
                else if (spStr[index] != '/')
                  strcat_P((char *)MKSW_SEL_FILE, PSTR("/"));

                if (file_writer.fileTransfer == 1) {
                  char dosName[TERN(LONG_FILENAME_WRITE_SUPPORT, LONG_FILENAME_BYTES, SHORT_FILENAME_BYTES)];
                  MString<sizeof(MKSW_SEL_FILE) - 1> fileName;
                  if (has_path_selected == 1) {
                    fileName = &spStr[index + 3];
                    strcat_P((char *)MKSW_SEL_FILE, PSTR("/"));
                  }
                  else fileName = &spStr[index];
                  if (!sanitizeName(&fileName, dosName))
                    strcpy_P(MKSW_SEL_FILE, PSTR("notValid"));
                  strcat((char *)MKSW_SEL_FILE, dosName);
                  fileName.copyto(MKSW_SEL_LONGNAME, sizeof(MKSW_SEL_LONGNAME) - 1);
                }
                else {
                  strcat((char *)MKSW_SEL_FILE, &spStr[index]);
                  MString<80>(&spStr[index]).copyto(MKSW_SEL_LONGNAME, sizeof(MKSW_SEL_LONGNAME) - 1);
                }

              }
              else
                strcpy(MKSW_SEL_FILE, &spStr[index]);

              char *cur_name = strrchr(MKSW_SEL_FILE,'/');

              card.openFileRead(cur_name);

              // An uploaded file is stored under its sanitized (8.3) name, so a long name
              // from the host isn't found as given. Try the name the upload would have used.
              if (!card.isFileOpen() && cur_name && MKSW_WIFI_TYPE == ESP_WIFI) {
                char dosName[TERN(LONG_FILENAME_WRITE_SUPPORT, LONG_FILENAME_BYTES, SHORT_FILENAME_BYTES)];
                if (sanitizeName(cur_name + 1, dosName)) {
                  strcpy(cur_name + 1, dosName);
                  card.openFileRead(cur_name);
                }
              }

              if (card.isFileOpen())
                print_to_wifi("File selected\r\n");
              else {
                print_to_wifi("file.open failed\r\n");
                strcpy_P(MKSW_SEL_FILE, PSTR("notValid"));
              }
              send_ok_to_wifi();
            }
          }
        }
        break;

      case 24:
        if (strcmp_P(MKSW_SEL_FILE, PSTR("notValid")) != 0) {
          if (MKSW_PRINT_STATE == IDLE) {
            MKSW_UI_CLEAR();
            MKSW_UI_TIME_RESET();
            MKSW_UI_TIME_START();
            MKSW_UI_PREVIEW(MKSW_SEL_FILE);
            MKSW_PRINT_STATE = WORKING;
            MKSW_UI_PRINTING();

            #if HAS_MEDIA
              if (!MKSW_UI_PREVIEW_DONE) {
                char *cur_name = strrchr(MKSW_SEL_FILE, '/');

                MediaFile file;
                MediaFile *curDir;
                card.abortFilePrintNow();
                const char * const fname = card.diveToFile(false, curDir, cur_name);
                if (!fname) return;
                if (file.open(curDir, fname, O_READ)) {
                  MKSW_CUR_FILESIZE = file.fileSize();
                  file.close();
                  MKSW_SETTINGS_SAVE();
                }
                card.openFileRead(cur_name);
                if (card.isFileOpen()) {
                  //saved_feedrate_percentage = motion.feedrate_percentage;
                  motion.feedrate_percentage = 100;
                  TERN_(HAS_EXTRUDERS, planner.set_flow(0, 100));
                  E_TERN_(planner.set_flow(1, 100));
                  card.startOrResumeFilePrinting();
                  MKSW_JOB_STARTED();
                  TERN_(POWER_LOSS_RECOVERY, recovery.prepare());
                  MKSW_UI_CLEAR_ONCE();
                }
              }
            #endif
          }
          else if (MKSW_PRINT_STATE == PAUSED) {
            MKSW_PRINT_STATE = RESUMING;
            MKSW_RESUME_PRINT();
            MKSW_UI_CLEAR();
            MKSW_UI_TIME_START();

            MKSW_UI_SHOW_PREVIEW();
            MKSW_UI_PRINTING();
          }
          else if (MKSW_PRINT_STATE == REPRINTING) {
            MKSW_PRINT_STATE = REPRINTED;
            MKSW_UI_CLEAR();
            MKSW_UI_TIME_START();
            MKSW_UI_SHOW_PREVIEW();
            MKSW_UI_PRINTING();
          }
        }
        send_ok_to_wifi();
        break;

      case 25:
        // Pause print file
        if (MKSW_PRINT_STATE == WORKING) {
          MKSW_UI_TIME_STOP();

          MKSW_UI_CLEAR();

          #if HAS_MEDIA
            MKSW_PAUSE_PRINT();
            MKSW_PRINT_STATE = PAUSING;
          #endif
          MKSW_UI_SHOW_PREVIEW();
          MKSW_UI_PRINTING();
          send_ok_to_wifi();
        }
        break;

      case 26:
        // Stop print file
        if (MKSW_PRINT_STATE == WORKING || MKSW_PRINT_STATE == PAUSED || MKSW_PRINT_STATE == REPRINTING) {
          MKSW_UI_TIME_STOP();

          MKSW_UI_CLEAR();
          #if HAS_MEDIA
            MKSW_PRINT_STATE = IDLE;
            card.abortFilePrintSoon();
          #endif

          MKSW_UI_READY_PRINT();

          send_ok_to_wifi();
        }
        break;

      case 27:
        // Report print rate
        if (MKSW_PRINT_STATE == WORKING || MKSW_PRINT_STATE == PAUSED|| MKSW_PRINT_STATE == REPRINTING) {
          print_rate = TERN0(HAS_MEDIA, card.percentDone());
          ZERO(tempBuf);
          sprintf_P(tempBuf, PSTR("M27 %d\r\n"), print_rate);
          print_to_wifi(tempBuf);
        }
        break;

      case 28:
        // Begin to transfer file to filesys
        if (spStr && MKSW_PRINT_STATE == IDLE) {

          int index = 0;
          while (spStr[index] == ' ') index++;

          if (strstr_P(&spStr[index], PSTR(".g")) || strstr_P(&spStr[index], PSTR(".G"))) {
            saveFileName = &spStr[index];

            mount_file_sys(MKSW_FILESYS_TYPE);

            #if HAS_MEDIA
              // Create the file that was named, in the root, under the name an upload would give it
              char dosName[UPLOAD_NAME_BYTES];
              const bool named = sanitizeName(&saveFileName, dosName);
              if (named) card.openFileWrite(MString<UPLOAD_NAME_BYTES>('/', dosName));
              if (named && card.isFileOpen()) {
                wifi_ret_ack();
                print_to_wifi(MString<ESP_FILE_NAME_MAX + 20>(F("Writing to file: "), &saveFileName, F("\r\n")));
                wifi_link_state = WIFI_WAIT_TRANS_START;
              }
              else {
                wifi_link_state = WIFI_CONNECTED;
                MKSW_UI_CLEAR();
                MKSW_UI_DIALOG(DIALOG_TRANSFER_NO_DEVICE);
              }
            #endif
          }
        }
        break;

      case 105:
      case 991:
        ZERO(tempBuf);
        // M105 (from a network client): reply "ok T:..." on one line, like Marlin's own serial
        // reply. The MKS WiFi module passes such lines through verbatim, whereas it handles
        // lines starting with "T:" itself (for M991 status polling) instead of passing them on.
        snprintf_P(tempBuf, sizeof(tempBuf), cmd_value == 105
            ? PSTR("ok T:%d /%d B:%d /%d T0:%d /%d T1:%d /%d @:0 B@:0\r\n")
            : PSTR("T:%d /%d B:%d /%d T0:%d /%d T1:%d /%d @:0 B@:0\r\n"),
          thermalManager.wholeDegHotend(0), thermalManager.degTargetHotend(0),
          TERN0(HAS_HEATED_BED, thermalManager.wholeDegBed()),
          TERN0(HAS_HEATED_BED, thermalManager.degTargetBed()),
          thermalManager.wholeDegHotend(0), thermalManager.degTargetHotend(0),
          TERN0(HAS_MULTI_HOTEND, thermalManager.wholeDegHotend(1)),
          TERN0(HAS_MULTI_HOTEND, thermalManager.degTargetHotend(1))
        );

        print_to_wifi(tempBuf);
        break;

      case 992:
        if (MKSW_PRINT_STATE == WORKING || MKSW_PRINT_STATE == PAUSED) {
          ZERO(tempBuf);
          sprintf_P(tempBuf, PSTR("M992 %d%d:%d%d:%d%d\r\n"), MKSW_PRINT_HOURS/10, MKSW_PRINT_HOURS%10, MKSW_PRINT_MINUTES/10, MKSW_PRINT_MINUTES%10, MKSW_PRINT_SECONDS/10, MKSW_PRINT_SECONDS%10);
          wifi_ret_ack();
          print_to_wifi(tempBuf);
        }
        break;

      case 994:
        if (MKSW_PRINT_STATE == WORKING || MKSW_PRINT_STATE == PAUSED) {
          ZERO(tempBuf);
          // The name is only part of it: "M994 " + name + ';' + size + '\n'
          // must all fit. Skip the report rather than send a truncated path.
          if (snprintf_P(tempBuf, sizeof(tempBuf), PSTR("M994 %s;%d\n"), MKSW_SEL_FILE, (int)MKSW_CUR_FILESIZE) >= (int)sizeof(tempBuf)) return;
          wifi_ret_ack();
          print_to_wifi(tempBuf);
        }
        break;

      case 997:
        #define SENDIDLE "M997 IDLE\r\n"
        #define SENDPRINTING "M997 PRINTING\r\n"
        #define SENDPAUSE "M997 PAUSE\r\n"
        switch (MKSW_PRINT_STATE) {
          default: break;
          case IDLE:       wifi_ret_ack(); print_to_wifi(SENDIDLE); break;
          case WORKING:    wifi_ret_ack(); print_to_wifi(SENDPRINTING); break;
          case PAUSED:     wifi_ret_ack(); print_to_wifi(SENDPAUSE); break;
          case REPRINTING: wifi_ret_ack(); print_to_wifi(SENDPAUSE); break;
        }
        // Only the LVGL screens show the network list. Asking for it makes a module
        // that is hosting its own access point leave that mode to scan.
        #if HAS_MKS_WIFI_UI
          if (!MKSW_COMMAND_SEND) get_wifi_list_command_send();
        #endif
        break;

      case 998:
        if (MKSW_PRINT_STATE == IDLE) {
          const int v = spStr ? atoi(spStr) : -1;
          if (v == 0 || v == 1) set_cur_file_sys(v);
          wifi_ret_ack();
        }
        break;

      case 115:
        ZERO(tempBuf);
        send_ok_to_wifi();
        #define SENDFW "FIRMWARE_NAME:Robin_nano\r\n"
        print_to_wifi(SENDFW);
        TERN_(BINARY_GCODE, print_to_wifi("Cap:BINARY_GCODE:1\r\n"));  // The module then stores .bgcode uploads as they are sent
        break;

      default:
        strcat_P((char *)cmd_line, PSTR("\n"));

        const uint32_t left = espGcodeFifo.free();

        if (left >= strlen((const char *)cmd_line)) {
          for (uint32_t index = 0; index < strlen((const char *)cmd_line); index++) {
            espGcodeFifo.Buffer[espGcodeFifo.w] = cmd_line[index];
            espGcodeFifo.w = (espGcodeFifo.w + 1) % (WIFI_GCODE_BUFFER_SIZE);
          }
          if (left >= strlen((const char *)cmd_line) + (WIFI_GCODE_BUFFER_LEAST_SIZE))
            send_ok_to_wifi();
          else
            need_ok_later++;
        }
        break;
    }
  }
  else {
    // Add another linefeed to the command, terminate with null
    strcat_P((char *)cmd_line, PSTR("\n"));

    const uint32_t left_g = espGcodeFifo.free();

    if (left_g >= strlen((char * const)cmd_line)) {
      for (uint32_t index = 0; index < strlen((char * const)cmd_line); index++) {
        espGcodeFifo.Buffer[espGcodeFifo.w] = cmd_line[index];
        espGcodeFifo.w = (espGcodeFifo.w + 1) % (WIFI_GCODE_BUFFER_SIZE);
      }
      if (left_g >= strlen((char * const)cmd_line) + (WIFI_GCODE_BUFFER_LEAST_SIZE))
        send_ok_to_wifi();
      else
        need_ok_later++;
    }
  }
}

static int32_t charAtArray(const uint8_t *_array, uint32_t _arrayLen, uint8_t _char) {
  for (uint32_t i = 0; i < _arrayLen; i++)
    if (*(_array + i) == _char) return i;
  return -1;
}

void get_wifi_list_command_send() {
  uint8_t cmd_wifi_list[] = { 0xA5, 0x07, 0x00, 0x00, 0xFC };
  raw_send_to_wifi(cmd_wifi_list, COUNT(cmd_wifi_list));
}

static void net_msg_handle(const uint8_t * const msg, const uint16_t msgLen) {
  int wifiNameLen, wifiKeyLen, hostLen, id_len, ver_len;

  if (msgLen <= 0) return;

  // IP address
  sprintf_P(ipPara.ip_addr, PSTR("%d.%d.%d.%d"), msg[0], msg[1], msg[2], msg[3]);

  // port connect state
  switch (msg[6]) {
    case 0x0A: wifi_link_state = WIFI_CONNECTED; break;
    case 0x0E: wifi_link_state = WIFI_EXCEPTION; break;
    default:   wifi_link_state = WIFI_NOT_CONFIG; break;
  }

  // mode
  wifiPara.mode = msg[7];

  // WiFi name
  wifiNameLen = msg[8];
  wifiKeyLen = msg[9 + wifiNameLen];
  if (wifiNameLen < 32) {
    ZERO(wifiPara.ap_name);
    memcpy(wifiPara.ap_name, &msg[9], wifiNameLen);

    OBJZERO(wifi_list.wifiConnectedName);
    memcpy(&wifi_list.wifiConnectedName, &msg[9], wifiNameLen);

    // WiFi key
    if (wifiKeyLen < 64) {
      ZERO(wifiPara.keyCode);
      memcpy(wifiPara.keyCode, &msg[10 + wifiNameLen], wifiKeyLen);
    }
  }

  cloud_para.state = msg[10 + wifiNameLen + wifiKeyLen];
  hostLen = msg[11 + wifiNameLen + wifiKeyLen];
  if (cloud_para.state) {
    if (hostLen < 96) {
      ZERO(cloud_para.hostUrl);
      memcpy(cloud_para.hostUrl, &msg[12 + wifiNameLen + wifiKeyLen], hostLen);
    }
    cloud_para.port = msg[12 + wifiNameLen + wifiKeyLen + hostLen] + (msg[13 + wifiNameLen + wifiKeyLen + hostLen] << 8);
  }

  // ID
  id_len = msg[14 + wifiNameLen + wifiKeyLen + hostLen];
  if (id_len == 20) {
    ZERO(cloud_para.id);
    memcpy(cloud_para.id, (const char *)&msg[15 + wifiNameLen + wifiKeyLen + hostLen], id_len);
  }
  ver_len = msg[15 + wifiNameLen + wifiKeyLen + hostLen + id_len];
  if (ver_len < 20) {
    ZERO(wifi_firm_ver);
    memcpy(wifi_firm_ver, (const char *)&msg[16 + wifiNameLen + wifiKeyLen + hostLen + id_len], ver_len);
  }

  #if ENABLED(MKS_WIFI_SHOW_MAC)
    // MAC address, from module firmware that adds it after the version
    const uint16_t mac_pos = 16 + wifiNameLen + wifiKeyLen + hostLen + id_len + ver_len;
    if (msgLen >= mac_pos + 7 && msg[mac_pos] == 6) {
      const uint8_t * const mac = &msg[mac_pos + 1];
      sprintf_P(wifi_mac, PSTR("%02X:%02X:%02X:%02X:%02X:%02X"), mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
  #endif

  if (MKSW_CONFIG_WIFI) {
    if ((wifiPara.mode != MKSW_MODE_SEL)
      || (strncmp(wifiPara.ap_name, (const char *)MKSW_WIFI_NAME, 32) != 0)
      || (strncmp(wifiPara.keyCode, (const char *)MKSW_WIFI_KEY, 64) != 0)) {
      package_to_wifi(WIFI_PARA_SET, (uint8_t *)0, 0);
    }
    else MKSW_CONFIG_WIFI = false;
  }
  if (cfg_cloud_flag == 1) {
    if (((cloud_para.state >> 4) != (char)MKSW_CLOUD_ENABLE)
      || (strncmp(cloud_para.hostUrl, (const char *)MKSW_CLOUD_HOSTURL, 96) != 0)
      || (cloud_para.port != MKSW_CLOUD_PORT)
    ) package_to_wifi(WIFI_CLOUD_CFG, (uint8_t *)0, 0);
    else
      cfg_cloud_flag = 0;
  }
}

static void wifi_list_msg_handle(const uint8_t * const msg, const uint16_t msgLen) {
  int wifiNameLen,wifiMsgIdex = 1;
  int8_t wifi_name_is_same = 0;
  int8_t i, j;
  int8_t wifi_name_num = 0;
  uint8_t *str = 0;
  int8_t valid_name_num;

  if (msgLen <= 0) return;
  if (MKSW_UI_BUSY_TYPING()) return;

  wifi_list.getNameNum = msg[0];

  if (wifi_list.getNameNum < 20) {
    MKSW_COMMAND_SEND = true;
    ZERO(wifi_list.wifiName);
    wifi_name_num = wifi_list.getNameNum;
    valid_name_num = 0;
    str = wifi_list.wifiName[0];

    if (wifi_list.getNameNum > 0) wifi_list.currentWifipage = 1;

    for (i = 0; i < wifi_list.getNameNum; i++) {
      wifiNameLen = msg[wifiMsgIdex++];
      if (wifiNameLen < 32) {
        memset(str, 0, WIFI_NAME_BUFFER_SIZE);
        memcpy(str, &msg[wifiMsgIdex], wifiNameLen);
        for (j = 0; j < valid_name_num; j++) {
          if (strcmp((const char *)str, (const char *)wifi_list.wifiName[j]) == 0) {
            wifi_name_is_same = 1;
            break;
          }
        }

        if (wifi_name_is_same != 1 && str[0] > 0x80)
          wifi_name_is_same = 1;

        if (wifi_name_is_same == 1) {
          wifi_name_is_same = 0;
          wifiMsgIdex  +=  wifiNameLen;
          wifiMsgIdex  +=  1;
          wifi_name_num--;
          //i--;
          continue;
        }
        if (i < WIFI_TOTAL_NUMBER - 1)
          str = wifi_list.wifiName[++valid_name_num];
      }
      wifiMsgIdex += wifiNameLen;
      wifi_list.RSSI[i] = msg[wifiMsgIdex++];
    }
    wifi_list.getNameNum = wifi_name_num;
    wifi_list.getPage = wifi_list.getNameNum / NUMBER_OF_PAGE + ((wifi_list.getNameNum % NUMBER_OF_PAGE) != 0);
    wifi_list.nameIndex = 0;

    MKSW_UI_LIST_REFRESH();
  }
}

static void gcode_msg_handle(const uint8_t * const msg, const uint16_t msgLen) {
  uint8_t gcodeBuf[100] = { 0 };

  if (msgLen <= 0) return;

  char *index_s = (char *)msg,
       *index_e = strchr((char *)msg, '\n');
  if (*msg == 'N') {
    index_s = strchr((char *)msg, ' ');
    while (*index_s == ' ') index_s++;
  }
  while ((index_e != 0) && ((int)index_s < (int)index_e)) {
    if ((int)(index_e - index_s) < (int)sizeof(gcodeBuf)) {
      ZERO(gcodeBuf);
      memcpy(gcodeBuf, index_s, index_e - index_s + 1);
      wifi_gcode_exec(gcodeBuf);
    }
    while ((*index_e == '\r') || (*index_e == '\n')) index_e++;
    index_s = index_e;
    index_e = strchr(index_s, '\n');
  }
}

/**
 * Convert a UTF-8 name in place. The result is never longer than the input,
 * and 'source' needs room for Len + 1 bytes.
 */
void utf8_2_unicode(uint8_t *source, uint8_t Len) {
  uint8_t i = 0, char_i = 0, char_byte_num = 0;
  uint16_t u16_h, u16_m, u16_l, u16_value;
  for (;;) {
    char_byte_num = source[i] & 0xF0;
    if (source[i] < 0x80) { // ASCII -- 1 byte
      source[char_i++] = source[i++];
    }
    else if (char_byte_num == 0xC0 || char_byte_num == 0xD0) { // -- 2 byte
      u16_h = (((uint16_t)source[i] << 8) & 0x1F00) >> 2;
      u16_l = ((uint16_t)source[i + 1] & 0x003F);
      u16_value = (u16_h | u16_l);
      source[char_i] = (uint8_t)((u16_value & 0xFF00) >> 8);
      source[char_i + 1] = (uint8_t)(u16_value & 0x00FF);
      i += 2;
      char_i += 2;
    }
    else if (char_byte_num == 0xE0) { // -- 3 byte
      u16_h = (((uint16_t)source[i] << 8) & 0x0F00) << 4;
      u16_m = (((uint16_t)source[i + 1] << 8) & 0x3F00) >> 2;
      u16_l = ((uint16_t)source[i + 2] & 0x003F);
      u16_value = (u16_h | u16_m | u16_l);
      source[char_i] = (uint8_t)((u16_value & 0xFF00) >> 8);
      source[char_i + 1] = (uint8_t)(u16_value & 0x00FF);
      i += 3;
      char_i += 2;
    }
    else if (char_byte_num == 0xF0) { // -- 4 byte
      i += 4;
      //char_i += 3;
    }
    else
      break;

    if (i >= Len || i >= 255) break;
  }
  source[char_i] = '\0';
}

static void file_first_msg_handle(const uint8_t * const msg, const uint16_t msgLen) {
  const uint8_t fileNameLen = *msg;

  if (msgLen != fileNameLen + 5 || fileNameLen > ESP_FILE_NAME_MAX) return;

  // Reset file_writer completely to prevent stale state from a previous transfer
  OBJZERO(file_writer);

  file_writer.fileLen = *((uint32_t *)(msg + 1));

  saveFileName.setn((const char *)msg + 5, fileNameLen);

  utf8_2_unicode((uint8_t *)&saveFileName, fileNameLen);

  ZERO(MKSW_FILE_BUF);

  saveFilePath.clear();

  if (MKSW_FILESYS_TYPE == FILE_SYS_SD) {
    #if HAS_MEDIA
      card.mount();
      if (!card.isMounted()) {
        MKSW_UI_CLEAR();
        upload_result = 2;
        wifiTransError.flag = 1;
        wifiTransError.start_tick = getWifiTick();
        MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);
        send_upload_note(UPLOAD_FAILED);
        return;
      }
    #endif
  }
  else if (MKSW_FILESYS_TYPE == FILE_SYS_USB) {
    // nothing
  }
  file_writer.write_index = 0;
  lastFragment = -1;

  wifiTransError.flag = 0;
  wifiTransError.start_tick = 0;
  wifiTransError.now_tick = 0;

  TERN_(HAS_MEDIA, card.closefile());

  wifi_delay(1000);

  #if HAS_MEDIA
    char dosName[TERN(LONG_FILENAME_WRITE_SUPPORT, LONG_FILENAME_BYTES, SHORT_FILENAME_BYTES)];

    if (!sanitizeName(&saveFileName, dosName)) {
      MKSW_UI_CLEAR();
      upload_result = 2;
      wifiTransError.flag = 1;
      wifiTransError.start_tick = getWifiTick();
      MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);
      send_upload_note(UPLOAD_FAILED);
      return;
    }
    saveFilePath = dosName;

    card.cdroot();
    upload_file.close();

    upload_file = MediaFile();
    const char * const fname = card.diveToFile(false, upload_curDir, &saveFilePath);

    if (!upload_file.open(upload_curDir, fname, O_CREAT | O_WRITE | O_TRUNC)) {
      MKSW_UI_CLEAR();
      upload_result = 2;

      wifiTransError.flag = 1;
      wifiTransError.start_tick = getWifiTick();

      MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);
      send_upload_note(UPLOAD_FAILED);
      return;
    }

    upload_file.getpos(&pos);
  #endif // HAS_MEDIA

  wifi_link_state = WIFI_TRANS_FILE;

  upload_result = 1;
  send_upload_note(UPLOAD_STARTED);

  MKSW_UI_CLEAR();
  MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);

  MKSW_UI_TASK();

  file_writer.tick_begin = getWifiTick();

  file_writer.fileTransfer = 1;
}

#define FRAG_MASK ~_BV32(31)

static void file_fragment_msg_handle(const uint8_t * const msg, const uint16_t msgLen) {
  const uint32_t frag = *((uint32_t *)msg);
  if ((frag & FRAG_MASK) != (uint32_t)(lastFragment + 1)) {
    upload_file.close();  // Close file before aborting to prevent FAT corruption
    ZERO(MKSW_FILE_BUF);
    file_writer.write_index = 0;
    wifi_link_state = WIFI_CONNECTED;
    upload_result = 2;
  }
  else {
    if (write_to_file((char *)msg + 4, msgLen - 4) < 0) {
      upload_file.close();  // Close file before aborting to prevent FAT corruption
      ZERO(MKSW_FILE_BUF);
      file_writer.write_index = 0;
      wifi_link_state = WIFI_CONNECTED;
      upload_result = 2;
      return;
    }
    lastFragment = frag;

    if ((frag & (~FRAG_MASK)) != 0) {
      wifiDmaRcvFifo.receiveEspData = false;
      int res = upload_file.write(MKSW_FILE_BUF, file_writer.write_index);
      if (res == -1) {
        upload_file.close();
        const char * const fname = card.diveToFile(false, upload_curDir, &saveFilePath);
        if (upload_file.open(upload_curDir, fname, O_WRITE)) {
          upload_file.setpos(&pos);
          res = upload_file.write(MKSW_FILE_BUF, file_writer.write_index);
        }
      }
      // The file is saved once the last data and its directory entry are written
      const bool stored = upload_file.close() && res != -1;

      ZERO(MKSW_FILE_BUF);
      file_writer.write_index = 0;

      MediaFile file, *curDir;
      const char * const fname = card.diveToFile(false, curDir, &saveFilePath);
      const bool success = stored && file.open(curDir, fname, O_READ);
      if (!success) {
        wifi_link_state = WIFI_CONNECTED;
        upload_result = 2;
        return;
      }
      MKSW_CUR_FILESIZE = file.fileSize();
      file.close();

      file_writer.tick_end = getWifiTick();
      upload_time_sec = getWifiTickDiff(file_writer.tick_begin, file_writer.tick_end) / 1000;
      upload_size = MKSW_CUR_FILESIZE;
      wifi_link_state = WIFI_CONNECTED;
      upload_result = 3;
    }
  }
}

void esp_data_parser(char *cmdRxBuf, int len) {
  int32_t head_pos, tail_pos;
  uint16_t cpyLen;
  int16_t leftLen = len;
  bool loop_again = false;

  ESP_PROTOC_FRAME esp_frame;

  while (leftLen > 0 || loop_again) {
    loop_again = false;

    if (esp_msg_index != 0) {
      head_pos = 0;
      cpyLen = (leftLen < (int16_t)((sizeof(esp_msg_buf) - esp_msg_index)) ? leftLen : sizeof(esp_msg_buf) - esp_msg_index);

      memcpy(&esp_msg_buf[esp_msg_index], cmdRxBuf + len - leftLen, cpyLen);

      esp_msg_index += cpyLen;

      leftLen -= cpyLen;
      tail_pos = charAtArray(esp_msg_buf, esp_msg_index, ESP_PROTOC_TAIL);

      if (tail_pos == -1) {
        if (esp_msg_index >= sizeof(esp_msg_buf)) {
          ZERO(esp_msg_buf);
          esp_msg_index = 0;
        }
        return;
      }
    }
    else {
      head_pos = charAtArray((uint8_t const *)&cmdRxBuf[len - leftLen], leftLen, ESP_PROTOC_HEAD);
      if (head_pos == -1) return;

      ZERO(esp_msg_buf);
      memcpy(esp_msg_buf, &cmdRxBuf[len - leftLen + head_pos], leftLen - head_pos);

      esp_msg_index = leftLen - head_pos;

      leftLen = 0;
      head_pos = 0;
      tail_pos = charAtArray(esp_msg_buf, esp_msg_index, ESP_PROTOC_TAIL);
      if (tail_pos == -1) {
        if (esp_msg_index >= sizeof(esp_msg_buf)) {
          ZERO(esp_msg_buf);
          esp_msg_index = 0;
        }
        return;
      }
    }

    esp_frame.type = esp_msg_buf[1];
    if (  esp_frame.type != ESP_TYPE_NET
       && esp_frame.type != ESP_TYPE_GCODE
       && esp_frame.type != ESP_TYPE_FILE_FIRST
       && esp_frame.type != ESP_TYPE_FILE_FRAGMENT
       && esp_frame.type != ESP_TYPE_WIFI_LIST
    ) {
      ZERO(esp_msg_buf);
      esp_msg_index = 0;
      return;
    }

    esp_frame.dataLen = esp_msg_buf[2] + (esp_msg_buf[3] << 8);

    if ((int)(4 + esp_frame.dataLen) > (int)(sizeof(esp_msg_buf))) {
      ZERO(esp_msg_buf);
      esp_msg_index = 0;
      return;
    }

    if (esp_msg_buf[4 + esp_frame.dataLen] != ESP_PROTOC_TAIL) {
      if (esp_msg_index >= sizeof(esp_msg_buf)) {
        ZERO(esp_msg_buf);
        esp_msg_index = 0;
      }
      return;
    }

    esp_frame.data = &esp_msg_buf[4];
    switch (esp_frame.type) {
      case ESP_TYPE_NET:
        net_msg_handle(esp_frame.data, esp_frame.dataLen);
        break;
      case ESP_TYPE_GCODE:
        gcode_msg_handle(esp_frame.data, esp_frame.dataLen);
        break;
      case ESP_TYPE_FILE_FIRST:
        file_first_msg_handle(esp_frame.data, esp_frame.dataLen);
        break;
      case ESP_TYPE_FILE_FRAGMENT:
        file_fragment_msg_handle(esp_frame.data, esp_frame.dataLen);
        break;
      case ESP_TYPE_WIFI_LIST:
        wifi_list_msg_handle(esp_frame.data, esp_frame.dataLen);
        break;
      default: break;
    }

    esp_msg_index = cut_msg_head(esp_msg_buf, esp_msg_index, esp_frame.dataLen  + 5);
    if (esp_msg_index > 0) {
      if (charAtArray(esp_msg_buf, esp_msg_index,  ESP_PROTOC_HEAD) == -1) {
        ZERO(esp_msg_buf);
        esp_msg_index = 0;
        return;
      }
      if ((charAtArray(esp_msg_buf, esp_msg_index,  ESP_PROTOC_HEAD) != -1) && (charAtArray(esp_msg_buf, esp_msg_index, ESP_PROTOC_TAIL) != -1))
        loop_again = true;
    }
  }
}

int32_t tick_net_time1, tick_net_time2;
int32_t readWifiFifo(uint8_t *retBuf, uint32_t bufLen) {
  unsigned char tmpR = wifiDmaRcvFifo.read_cur;
  if (bufLen >= UDISKBUFLEN && wifiDmaRcvFifo.state[tmpR] == udisk_buf_full) {
    memcpy(retBuf, (unsigned char *)wifiDmaRcvFifo.bufferAddr[tmpR], UDISKBUFLEN);
    wifiDmaRcvFifo.state[tmpR] = udisk_buf_empty;
    wifiDmaRcvFifo.read_cur = (tmpR + 1) % TRANS_RCV_FIFO_BLOCK_NUM;
    return UDISKBUFLEN;
  }
  return 0;
}

void stopEspTransfer() {
  if (wifi_link_state == WIFI_TRANS_FILE)
    wifi_link_state = WIFI_CONNECTED;

  upload_file.close();
  TERN_(HAS_MEDIA, card.closefile());

  const int transfer_result = upload_result;

  if (upload_result != 3) {
    wifiTransError.flag = 1;
    wifiTransError.start_tick = getWifiTick();
    card.removeFile(&saveFilePath);
  }
  else
    card.cdroot(); // The file was written directly. Update the file count and sorted list.

   // Reset all transfer state to init-like condition for a clean next transfer
  ZERO(esp_msg_buf);
  esp_msg_index = 0;
  OBJZERO(file_writer);
  ZERO(MKSW_FILE_BUF);
  saveFileName.clear();
  saveFilePath.clear();
  lastFragment = 0;
  upload_result = 0;
  upload_time_sec = 0;
  upload_size = 0;
  esp_state = TRANSFER_IDLE;
  need_ok_later = 0;

  // Reset DMA receive FIFO so no stale buffers leak into the next transfer
  for (uint8_t i = 0; i < TRANS_RCV_FIFO_BLOCK_NUM; i++)
    wifiDmaRcvFifo.state[i] = udisk_buf_empty;
  wifiDmaRcvFifo.read_cur = 0;
  wifiDmaRcvFifo.write_cur = 0;
  wifiDmaRcvFifo.receiveEspData = false;

  wifi_delay(200);
  WIFI_IO1_SET();

  // disable dma
  #ifdef __STM32F1__
    dma_clear_isr_bits(WIFI_DMA_DEV, WIFI_DMA_CH);
    bb_peri_set_bit(&WIFI_USART_BASE->CR3, USART_CR3_DMAR_BIT, 0);
    dma_disable(WIFI_DMA_DEV, WIFI_DMA_CH);
  #else
    // First, abort any running dma
    HAL_DMA_Abort(&wifiUsartDMArx);
    // DeInit objects
    HAL_DMA_DeInit(&wifiUsartDMArx);
  #endif

  wifi_delay(200);
  changeFlashMode(true); // Set SPI flash to use DMA mode
  esp_port_begin(1);
  wifi_delay(200);

  TERN_(SPI_FLASH, W25QXX.init(SPI_QUARTER_SPEED));

  // ?? Workaround for SPI / Servo issues ??
  TERN_(HAS_TFT_LVGL_UI_SPI, SPI_TFT.spiInit(SPI_FULL_SPEED));
  TERN_(HAS_SERVOS, servo_init());
  TERN_(HAS_Z_SERVO_PROBE, probe.servo_probe_init());

  // The serial port is back at its normal rate, as the module's is
  if (transfer_result) send_upload_note(transfer_result == 3 ? UPLOAD_SAVED : UPLOAD_FAILED);

  if (wifiTransError.flag != 0x1) WIFI_IO1_RESET();
}

void wifi_rcv_handle() {
  int32_t len = 0;
  uint8_t ucStr[(UART_RX_BUFFER_SIZE) + 1] = {0};
  int8_t getDataF = 0;
  if (wifi_link_state == WIFI_TRANS_FILE) {
    #if 0
      if (WIFISERIAL.available() == UART_RX_BUFFER_SIZE) {
        for (uint16_t i=0;i<UART_RX_BUFFER_SIZE;i++) {
          ucStr[i] = WIFISERIAL.read();
          len++;
        }
      }
    #else
      #ifndef __STM32F1__
        if (wifiDmaRcvFifo.receiveEspData) storeRcvData(WIFISERIAL.wifiRxBuf, UART_RX_BUFFER_SIZE);
      #endif
      len = readWifiFifo(ucStr, UART_RX_BUFFER_SIZE);
    #endif
    if (len > 0) {
      esp_data_parser((char *)ucStr, len);
      if (wifi_link_state == WIFI_CONNECTED) {
        MKSW_UI_CLEAR();
        MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);
        stopEspTransfer();
      }
      getDataF = 1;
    }
    #ifdef __STM32F1__
      if (esp_state == TRANSFER_STORE) {
        if (storeRcvData(WIFISERIAL.wifiRxBuf, UART_RX_BUFFER_SIZE)) {
          esp_state = TRANSFERRING;
          esp_dma_pre();
          if (wifiTransError.flag != 0x1) WIFI_IO1_RESET();
        }
        else WIFI_IO1_SET();
      }
    #endif
  }
  else {
    len = readWifiBuf((int8_t *)ucStr, UART_RX_BUFFER_SIZE);
    if (len > 0) {
      esp_data_parser((char *)ucStr, len);
      if (wifi_link_state == WIFI_TRANS_FILE) {
        changeFlashMode(false); // Set SPI flash to use non-DMA mode
        wifi_delay(10);
        esp_port_begin(0);
        wifi_delay(10);
        tick_net_time1 = getWifiTick();   // Start the no-data timeout, in case no fragment ever arrives
        #ifndef __STM32F1__
          wifiDmaRcvFifo.receiveEspData = true;
          return;
        #endif
      }
      if (wifiTransError.flag != 0x1) WIFI_IO1_RESET();
      getDataF = 1;
    }
    // Send the held-back oks once the buffer has room for another line
    for (uint32_t left = espGcodeFifo.free(); need_ok_later && left >= (WIFI_GCODE_BUFFER_LEAST_SIZE); left -= (WIFI_GCODE_BUFFER_LEAST_SIZE)) {
      need_ok_later--;
      send_ok_to_wifi();
    }
  }

  if (getDataF == 1)
    tick_net_time1 = getWifiTick();
  else {
    tick_net_time2 = getWifiTick();

    if (wifi_link_state == WIFI_TRANS_FILE) {
      if (tick_net_time1 && getWifiTickDiff(tick_net_time1, tick_net_time2) > 8000) {
        wifi_link_state = WIFI_CONNECTED;
        upload_result = 2;
        MKSW_UI_CLEAR();
        stopEspTransfer();
        MKSW_UI_DIALOG(DIALOG_TYPE_UPLOAD_FILE);
      }
    }
    if (tick_net_time1 && getWifiTickDiff(tick_net_time1, tick_net_time2) > 10000)
      wifi_link_state = WIFI_NOT_CONFIG;

    if (tick_net_time1 && getWifiTickDiff(tick_net_time1, tick_net_time2) > 120000) {
      wifi_link_state = WIFI_NOT_CONFIG;
      wifi_reset();
      tick_net_time1 = getWifiTick();
    }
  }

  if (wifiTransError.flag == 0x1) {
    wifiTransError.now_tick = getWifiTick();
    if (getWifiTickDiff(wifiTransError.start_tick, wifiTransError.now_tick) > (WAIT_ESP_TRANS_TIMEOUT_TICK)) {
      wifiTransError.flag = 0;
      WIFI_IO1_RESET();
    }
  }
}

void wifi_looping() {
  MKSW_SYNC_PRINT_STATE();
  do {
    wifi_rcv_handle();
    hal.watchdog_refresh();
  } while (wifi_link_state == WIFI_TRANS_FILE);
}

/**
 * Configured defaults for the network settings. Called by settings.reset(),
 * so a stored SSID from EEPROM is not overwritten at boot.
 * Without WIFI_SSID the SSID stays empty, so the module keeps its own network.
 */
void mks_wifi_reset_settings() {
  OBJZERO(mks_wifi);
  #ifdef WIFI_SSID
    strcpy_P((char *)mks_wifi.ssid, PSTR(WIFI_AP_NAME));
    strcpy_P((char *)mks_wifi.key, PSTR(WIFI_KEY_CODE));
  #endif
  mks_wifi.mode = TERN(MKS_WIFI_AP_MODE, AP_MODEL, STA_MODEL);
}

/**
 * Ask the module to adopt the current settings. net_msg_handle() compares them
 * against what the module reports and re-sends until they match.
 */
void mks_wifi_apply_settings() {
  if (!mks_wifi.ssid[0]) return;    // Nothing configured; leave the module alone
  MKSW_WIFI_TYPE = ESP_WIFI;
  MKSW_CONFIG_WIFI = true;
}

/**
 * Seed the runtime protocol structs. Called from ui_cfg_init() with the LVGL
 * UI and from mks_esp_wifi_init() without it, so a UI-less build starts from
 * the same defaults instead of all-zeroes. Does not touch mks_wifi, which
 * belongs to Marlin's settings.
 */
void mks_wifi_init_settings() {
  MKSW_WIFI_TYPE = ESP_WIFI;
  MKSW_FILESYS_TYPE = FILE_SYS_SD;  // Uploads and listings mount the SD card first

  OBJZERO(wifiPara);
  OBJZERO(ipPara);
  strcpy_P(wifiPara.ap_name, PSTR(WIFI_AP_NAME));
  strcpy_P(wifiPara.keyCode, PSTR(WIFI_KEY_CODE));

  // client
  strcpy_P(ipPara.ip_addr, PSTR(IP_ADDR));
  strcpy_P(ipPara.mask, PSTR(IP_MASK));
  strcpy_P(ipPara.gate, PSTR(IP_GATE));
  strcpy_P(ipPara.dns, PSTR(IP_DNS));
  ipPara.dhcp_flag = IP_DHCP_FLAG;

  // AP
  strcpy_P(ipPara.dhcpd_ip, PSTR(AP_IP_ADDR));
  strcpy_P(ipPara.dhcpd_mask, PSTR(AP_IP_MASK));
  strcpy_P(ipPara.dhcpd_gate, PSTR(AP_IP_GATE));
  strcpy_P(ipPara.dhcpd_dns, PSTR(AP_IP_DNS));
  strcpy_P(ipPara.start_ip_addr, PSTR(IP_START_IP));
  strcpy_P(ipPara.end_ip_addr, PSTR(IP_END_IP));
  ipPara.dhcpd_flag = AP_IP_DHCP_FLAG;

  strcpy_P((char *)MKSW_CLOUD_HOSTURL, PSTR(MKS_WIFI_CLOUD_HOST));
  MKSW_CLOUD_PORT = MKS_WIFI_CLOUD_PORT;
}

void mks_esp_wifi_init() {
  #if !HAS_MKS_WIFI_UI
    mks_wifi_init_settings();   // With the LVGL UI this is done by ui_cfg_init()
  #endif

  mks_wifi_apply_settings();

  wifi_link_state = WIFI_NOT_CONFIG;

  SET_OUTPUT(WIFI_RESET_PIN);
  WIFI_SET();
  SET_OUTPUT(WIFI_IO1_PIN);
  #if PIN_EXISTS(WIFI_IO0)
    SET_INPUT_PULLUP(WIFI_IO0_PIN);
  #endif
  WIFI_IO1_SET();

  esp_state = TRANSFER_IDLE;
  esp_port_begin(1);
  #if WIFI_SERIAL_RUNTIME_HOOK
    MYSERIAL1.setHook(wifi_serial_write_hook, wifi_serial_end_of_message_hook, nullptr);
  #endif
  hal.watchdog_refresh();
  wifi_reset();

  #if 0
  if (update_flag == 0) {
    res = f_open(&esp_upload.uploadFile, ESP_WEB_FIRMWARE_FILE,  FA_OPEN_EXISTING | FA_READ);
    if (res ==  FR_OK) {
      f_close(&esp_upload.uploadFile);

      wifi_delay(2000);

      if (usartFifoAvailable((SZ_USART_FIFO *)&WifiRxFifo) < 20) return;

      MKSW_UI_CLEAR();

      MKSW_UI_DIALOG(DIALOG_TYPE_UPDATE_ESP_FIRMWARE);
      if (wifi_upload(1) >= 0) {
        f_unlink("1:/MKS_WIFI_CUR");
        f_rename(ESP_WEB_FIRMWARE_FILE,"/MKS_WIFI_CUR");
      }
      MKSW_UI_RETURN();
      update_flag = 1;
    }
  }

  if (update_flag == 0) {
    res = f_open(&esp_upload.uploadFile, ESP_WEB_FILE,  FA_OPEN_EXISTING | FA_READ);
    if (res == FR_OK) {
      f_close(&esp_upload.uploadFile);

      wifi_delay(2000);

      if (usartFifoAvailable((SZ_USART_FIFO *)&WifiRxFifo) < 20) return;

      MKSW_UI_CLEAR();

      MKSW_UI_DIALOG(DIALOG_TYPE_UPDATE_ESP_DATA);

      if (wifi_upload(2) >= 0) {
        f_unlink("1:/MKS_WEB_CONTROL_CUR");
        f_rename(ESP_WEB_FILE,"/MKS_WEB_CONTROL_CUR");
      }
      MKSW_UI_RETURN();
    }
  }
  #endif

  wifiPara.decodeType = WIFI_DECODE_TYPE;
  wifiPara.baud = 115200;
  wifi_link_state = WIFI_NOT_CONFIG;
}

void mks_wifi_firmware_update(const bool force/*=false*/) {
  hal.watchdog_refresh();

  // Just look for it. openFileRead() would select it as the file to print.
  if (card.fileExists(ESP_FIRMWARE_FILE)) {

    wifi_delay(2000);
    hal.watchdog_refresh();

    // At startup nothing has drained the receive buffer yet, so bytes from the
    // module accumulate and this shows it's alive. Once wifi_rcv_handle() is
    // running the buffer is emptied continuously, so it proves nothing - skip
    // it when the update was asked for explicitly.
    if (!force && usartFifoAvailable((SZ_USART_FIFO *)&WifiRxFifo) < 20) {
      SERIAL_ECHOLNPGM("WiFi module not responding. " ESP_FIRMWARE_FILE " ignored.");
      return;
    }

    SERIAL_ECHOLNPGM("Updating WiFi module from " ESP_FIRMWARE_FILE "...");

    MKSW_UI_CLEAR();

    MKSW_UI_DIALOG(DIALOG_TYPE_UPDATE_ESP_FIRMWARE);

    MKSW_UI_TASK();
    hal.watchdog_refresh();

    if (wifi_upload(0) >= 0) {
      // Only if there's an old one, so a first run doesn't report a failed delete
      if (card.fileExists(ESP_FIRMWARE_FILE_RENAME))
        card.removeFile(ESP_FIRMWARE_FILE_RENAME);
      MediaFile file, *curDir;
      const char * const fname = card.diveToFile(false, curDir, ESP_FIRMWARE_FILE);
      if (file.open(curDir, fname, O_READ)) {
        file.rename(curDir, (char *)ESP_FIRMWARE_FILE_RENAME);
        file.close();
      }
      SERIAL_ECHOLNPGM("WiFi module updated. Renamed to " ESP_FIRMWARE_FILE_RENAME);
      mks_wifi_apply_settings();    // An ESP32 image replaces the module's stored network, so send it again
    }
    else {
      FSTR_P why;
      switch (esp_upload.uploadResult) {
        case connected:  why = F("no response from the ESP bootloader"); break;
        case timeout:    why = F("timed out"); break;
        case badReply:   why = F("bad reply"); break;
        case fileRead:   why = F("SD read error"); break;
        case emptyFile:  why = F("file is empty"); break;
        case wrongImage: why = F("the file isn't an image for this module's chip"); break;
        default:         why = F("protocol error"); break;
      }
      SERIAL_ECHOLNPGM("WiFi module update failed: ", why);
    }

    MKSW_UI_CLEAR();
  }
}

void get_wifi_commands() {
  static char wifi_line_buffer[MAX_CMD_SIZE];
  static bool wifi_comment_mode = false;
  static int wifi_read_count = 0;

  if (espGcodeFifo.wait_tick > 5) {
    while (!queue.ring_buffer.full() && (espGcodeFifo.r != espGcodeFifo.w)) {

      espGcodeFifo.wait_tick = 0;

      char wifi_char = espGcodeFifo.Buffer[espGcodeFifo.r];

      espGcodeFifo.r = (espGcodeFifo.r + 1) % (WIFI_GCODE_BUFFER_SIZE);

      /**
       * If the character ends the line
       */
      if (wifi_char == '\n' || wifi_char == '\r') {

        wifi_comment_mode = false; // end of line == end of comment

        if (!wifi_read_count) continue; // skip empty lines

        wifi_line_buffer[wifi_read_count] = 0; // terminate string
        wifi_read_count = 0; //reset buffer

        char* command = wifi_line_buffer;
        while (*command == ' ') command++; // skip any leading spaces

        // Movement commands alert when stopped
        if (marlin.isStopped()) {
          char* gpos = strchr(command, 'G');
          if (gpos) {
            switch (strtol(gpos + 1, nullptr, 10)) {
              case 0 ... 1:
                TERN_(ARC_SUPPORT, case 2 ... 3:)
                TERN_(BEZIER_CURVE_SUPPORT, case 5:)
                SERIAL_ECHOLNPGM(STR_ERR_STOPPED);
                LCD_MESSAGE(MSG_STOPPED);
                break;
            }
          }
        }

        #if DISABLED(EMERGENCY_PARSER)
          // Process critical commands early
          if (strcmp_P(command, PSTR("M108")) == 0) marlin.end_waiting();
          if (strcmp_P(command, PSTR("M112")) == 0) marlin.kill(FPSTR(M112_KILL_STR), nullptr, true);
          if (strcmp_P(command, PSTR("M410")) == 0) motion.quickstop_stepper();
        #endif

        // Add the command to the queue
        queue.TERN(WIFI_SERIAL_RUNTIME_HOOK, enqueue_wifi, enqueue_one)(wifi_line_buffer);
      }
      else if (wifi_read_count >= MAX_CMD_SIZE - 1) {

      }
      else { // it's not a newline, carriage return or escape char
        if (wifi_char == ';') wifi_comment_mode = true;
        if (!wifi_comment_mode) wifi_line_buffer[wifi_read_count++] = wifi_char;
      }
    }
  } // queue has space, serial has data
  else
    espGcodeFifo.wait_tick++;
}

int readWifiBuf(int8_t *buf, int32_t len) {
  int i = 0;
  while (i < len && WIFISERIAL.available())
    buf[i++] = WIFISERIAL.read();
  return i;
}

int usartFifoAvailable(SZ_USART_FIFO *fifo) { return WIFISERIAL.available(); }

#endif // MKS_WIFI_MODULE
