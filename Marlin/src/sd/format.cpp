/**
 * Marlin 3D Printer Firmware
 * Copyright (c) 2026 MarlinFirmware [https://github.com/MarlinFirmware/Marlin]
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

/**
 * format.cpp - Lay down an empty FAT32 volume
 *
 * Layout, following Microsoft's FAT specification (fatgen103):
 *   Block 0               MBR with one partition of type 0x0C (FAT32, LBA)
 *   PART_START            Boot sector, FSInfo at +1, backups of both at +6 and +7
 *   PART_START + 32       Two FATs
 *   then                  Cluster 2, the empty root directory, and the rest of the data area
 */

#include "../inc/MarlinConfig.h"

#if ENABLED(MEDIA_FORMAT)

#include "format.h"

namespace {

  constexpr uint32_t PART_START = 8192,   // 4 MiB, the SD Association's alignment for SDHC media
                     RESERVED = 32,       // Reserved blocks at the start of the partition
                     MIN_CLUSTERS = 65525; // Fewer than this would be read as FAT16

  uint8_t *block;                         // 512 bytes, from the caller

  void put16(const uint16_t at, const uint16_t v) { block[at] = v & 0xFF; block[at + 1] = v >> 8; }
  void put32(const uint16_t at, const uint32_t v) { put16(at, v & 0xFFFF); put16(at + 2, v >> 16); }

  // Write 'count' zero blocks from 'start', in groups so 'idle' can run between them.
  // Clear the buffer for each group, since code run by 'idle' may have used it.
  bool write_zeros(DiskIODriver * const dev, uint32_t start, uint32_t count, void (*idle)()) {
    while (count) {
      const uint32_t n = _MIN(count, 256UL);
      memset(block, 0, 512);
      if (dev->writeStart(start, n)) {
        for (uint32_t i = 0; i < n; ++i)
          if (!dev->writeData(block)) { dev->writeStop(); return false; }
        if (!dev->writeStop()) return false;
      }
      else {
        for (uint32_t i = 0; i < n; ++i)
          if (!dev->writeBlock(start + i, block)) return false;
      }
      start += n;
      count -= n;
      idle();
    }
    return true;
  }

  // The boot sector of the partition
  void make_boot_sector(const uint32_t partBlocks, const uint8_t perCluster, const uint32_t fatBlocks, const uint32_t volumeId) {
    memset(block, 0, 512);
    block[0] = 0xEB; block[1] = 0x58; block[2] = 0x90;  // Jump over the parameters
    memcpy(&block[3], "MSWIN4.1", 8);                   // The name fatgen103 recommends
    put16(11, 512);                                     // Bytes per block
    block[13] = perCluster;                             // Blocks per cluster
    put16(14, RESERVED);
    block[16] = 2;                                      // FAT count
    block[21] = 0xF8;                                   // Media type: fixed
    put16(24, 63);                                      // Sectors per track, heads: nominal
    put16(26, 255);
    put32(28, PART_START);                              // Blocks before the partition
    put32(32, partBlocks);
    put32(36, fatBlocks);                               // Blocks per FAT
    put32(44, 2);                                       // Root directory cluster
    put16(48, 1);                                       // FSInfo block
    put16(50, 6);                                       // Backup boot sector
    block[64] = 0x80;                                   // Drive number
    block[66] = 0x29;                                   // Extended boot signature
    put32(67, volumeId);
    memcpy(&block[71], "NO NAME    FAT32   ", 19);      // Volume label, file system type
    put16(510, 0xAA55);
  }

  void make_fsinfo(const uint32_t freeClusters) {
    memset(block, 0, 512);
    put32(0, 0x41615252);
    put32(484, 0x61417272);
    put32(488, freeClusters);
    put32(492, 3);                                      // First cluster to try
    put32(508, 0xAA550000);
  }

}

FSTR_P format_fat32(DiskIODriver * const dev, uint8_t * const buffer, void (*idle)()) {
  block = buffer;
  const uint32_t cardBlocks = dev->cardSize();
  if (!cardBlocks) return F("Media size unknown");
  if (cardBlocks <= PART_START + RESERVED) return F("Media too small");
  const uint32_t partBlocks = cardBlocks - PART_START;

  // Cluster size by partition size, as Windows chooses it for FAT32
  uint8_t perCluster = partBlocks <= 0x20000UL   ? 1     // 64 MiB:  512 bytes
                     : partBlocks <= 0x40000UL   ? 2     // 128 MiB: 1 KiB
                     : partBlocks <= 0x80000UL   ? 4     // 256 MiB: 2 KiB
                     : partBlocks <= 0x1000000UL ? 8     // 8 GiB:   4 KiB
                     : partBlocks <= 0x2000000UL ? 16    // 16 GiB:  8 KiB
                     : partBlocks <= 0x4000000UL ? 32    // 32 GiB:  16 KiB
                     : 64;                               //          32 KiB

  // FAT size from fatgen103. Use smaller clusters if there would be too few for FAT32.
  uint32_t fatBlocks, clusters;
  for (;;) {
    const uint32_t perFatBlock = (256UL * perCluster + 2) / 2;
    fatBlocks = (partBlocks - RESERVED + perFatBlock - 1) / perFatBlock;
    clusters = (partBlocks - RESERVED - 2 * fatBlocks) / perCluster;
    if (clusters >= MIN_CLUSTERS || perCluster == 1) break;
    perCluster >>= 1;
  }
  if (clusters < MIN_CLUSTERS) return F("Media too small for FAT32");

  const uint32_t fatStart = PART_START + RESERVED,
                 rootStart = fatStart + 2 * fatBlocks,
                 volumeId = millis() ^ cardBlocks;

  // Clear the reserved blocks, both FATs and the root directory. The boot sector and the
  // partition table go last, so the media only looks formatted once everything else is done.
  if (!write_zeros(dev, PART_START, RESERVED + 2 * fatBlocks, idle)) return F("Write failed");
  if (!write_zeros(dev, rootStart, perCluster, idle)) return F("Write failed");

  // The first FAT block of each FAT: media type, end-of-chain, and the root directory's one cluster
  memset(block, 0, 512);
  put32(0, 0x0FFFFFF8);
  put32(4, 0x0FFFFFFF);
  put32(8, 0x0FFFFFFF);
  if (!dev->writeBlock(fatStart, block) || !dev->writeBlock(fatStart + fatBlocks, block)) return F("Write failed");

  // FSInfo and its backup. The root directory uses one cluster.
  make_fsinfo(clusters - 1);
  if (!dev->writeBlock(PART_START + 1, block) || !dev->writeBlock(PART_START + 7, block)) return F("Write failed");

  // The third block of the boot record ends with the boot signature too
  memset(block, 0, 512);
  put16(510, 0xAA55);
  if (!dev->writeBlock(PART_START + 2, block) || !dev->writeBlock(PART_START + 8, block)) return F("Write failed");

  // Backup boot sector first, then the boot sector
  make_boot_sector(partBlocks, perCluster, fatBlocks, volumeId);
  if (!dev->writeBlock(PART_START + 6, block) || !dev->writeBlock(PART_START, block)) return F("Write failed");

  // Partition table, with one partition using the rest of the media
  memset(block, 0, 512);
  put32(440, volumeId);                                 // Disk signature
  block[446 + 1] = 0xFE; block[446 + 2] = 0xFF; block[446 + 3] = 0xFF;  // No CHS addresses: LBA only
  block[446 + 4] = 0x0C;                                // FAT32 with LBA
  block[446 + 5] = 0xFE; block[446 + 6] = 0xFF; block[446 + 7] = 0xFF;
  put32(446 + 8, PART_START);
  put32(446 + 12, partBlocks);
  put16(510, 0xAA55);
  if (!dev->writeBlock(0, block)) return F("Write failed");

  return nullptr;
}

#endif // MEDIA_FORMAT
