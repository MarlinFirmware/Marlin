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

#include "../inc/MarlinConfig.h"

/**
 * cardreader.cpp - SD card / USB flash drive file handling interface
 */

#if HAS_MEDIA

//#define DEBUG_CARDREADER

#include "cardreader.h"

#include "../libs/hex_print.h"
#include "../lcd/marlinui.h"

#if ENABLED(DWIN_CREALITY_LCD)
  #include "../lcd/dwin/creality/dwin.h"
#elif ENABLED(SOVOL_SV06_RTS)
  #include "../lcd/sovol_rts/sovol_rts.h"
#endif

#if ENABLED(CREALITY_RTS)
  #include "../lcd/rts/lcd_rts.h"
#endif

#if ENABLED(MEDIA_FORMAT)
  #include "format.h"
  #include "../MarlinCore.h"
#endif

#include "../module/planner.h"        // for synchronize
#include "../module/printcounter.h"
#include "../gcode/queue.h"
#include "../module/settings.h"
#include "../module/stepper/indirection.h"

#if ENABLED(EMERGENCY_PARSER)
  #include "../feature/e_parser.h"
#endif

#if ENABLED(POWER_LOSS_RECOVERY)
  #include "../feature/powerloss.h"
#endif

#if ENABLED(ADVANCED_PAUSE_FEATURE)
  #include "../feature/pause.h"
#endif

#if ENABLED(ONE_CLICK_PRINT)
  #include "../../src/lcd/menu/menu.h"
#endif

#define DEBUG_OUT ANY(DEBUG_CARDREADER, MARLIN_DEV_MODE)
#include "../core/debug_out.h"
#include "../libs/hex_print.h"

// extern

PGMSTR(M21_STR, "M21");
PGMSTR(M23_STR, "M23 %s");
PGMSTR(M24_STR, "M24");

// Functional instance. Stub instance maintained in MarlinCore.cpp.
CardReader card;

// public:

card_flags_t CardReader::flag;
char CardReader::filename[SHORT_FILENAME_BYTES], CardReader::longFilename[LONG_FILENAME_BYTES];

IF_DISABLED(NO_SD_AUTOSTART, uint8_t CardReader::autofile_index); // = 0

#if ENABLED(BINARY_FILE_TRANSFER)
  serial_index_t IF_DISABLED(HAS_MULTI_SERIAL, constexpr) CardReader::transfer_port_index;
#endif

// private:

MediaFile CardReader::root, CardReader::workDir, CardReader::workDirParents[MAX_DIR_DEPTH];
uint8_t CardReader::workDirDepth;
int16_t CardReader::nrItems = -1, CardReader::nextItem;
uint16_t CardReader::nextEntry;

#if ENABLED(SDCARD_SORT_ALPHA)

  #if ENABLED(SDSORT_GCODE)
    SortFlag CardReader::sort_alpha;
    int8_t CardReader::sort_folders;
    //bool CardReader::sort_reverse;
  #endif

  int16_t CardReader::sort_count;
  uint8_t *CardReader::sort_order;

  #if ENABLED(SDSORT_USES_RAM)

    #if ENABLED(SDSORT_CACHE_NAMES)
      char (*CardReader::sortshort)[SHORT_FILENAME_BYTES];
    #endif
    #if ENABLED(SDSORT_CACHE_NAMES) || DISABLED(SDSORT_USES_STACK)
      char (*CardReader::sortnames)[SORTED_LONGNAME_STORAGE];
    #endif

    #if HAS_FOLDER_SORTING
      #if ENABLED(SDSORT_DYNAMIC_RAM)
        uint8_t *CardReader::isDir;
      #elif ENABLED(SDSORT_CACHE_NAMES) || DISABLED(SDSORT_USES_STACK)
        uint8_t CardReader::isDir[(SDSORT_LIMIT + 7) >> 3];
      #endif
      #define IS_DIR(n) TEST(isDir[(n) >> 3], (n) & 0x07)
    #endif

  #endif // SDSORT_USES_RAM

#endif // SDCARD_SORT_ALPHA

#if HAS_SDCARD
  CardReader::sdcard_driver_t CardReader::media_driver_sdcard;
#endif

#if HAS_USB_FLASH_DRIVE
  DiskIODriver_USBFlash CardReader::media_driver_usbFlash;
#endif

DiskIODriver* CardReader::driver = (
  #if HAS_USB_FLASH_DRIVE && !DEFAULT_VOLUME_IS(SD_ONBOARD)
    &CardReader::media_driver_usbFlash
  #else
    &CardReader::media_driver_sdcard
  #endif
);

MarlinVolume CardReader::volume;
MediaFile CardReader::myfile;

#if HAS_MEDIA_SUBCALLS
  uint8_t CardReader::file_subcall_ctr;
  uint32_t CardReader::filespos[SD_PROCEDURE_DEPTH];
  char CardReader::proc_filenames[SD_PROCEDURE_DEPTH][MAXPATHNAMELENGTH];
#endif

uint32_t CardReader::filesize, CardReader::sdpos;

CardReader::CardReader() {
  #if ENABLED(SDCARD_SORT_ALPHA)
    #if DISABLED(SDSORT_DYNAMIC_RAM)
      static uint8_t sort_order_static[SDSORT_LIMIT];
      sort_order = sort_order_static;
    #endif
    #if ENABLED(SDSORT_CACHE_NAMES) && DISABLED(SDSORT_DYNAMIC_RAM)
      static char sortshort_static[SDSORT_LIMIT][SHORT_FILENAME_BYTES];
      sortshort = sortshort_static;
    #endif
    #if ENABLED(SDSORT_USES_RAM) && DISABLED(SDSORT_DYNAMIC_RAM) && (ENABLED(SDSORT_CACHE_NAMES) || DISABLED(SDSORT_USES_STACK))
      static char sortnames_static[SDSORT_LIMIT][SORTED_LONGNAME_STORAGE];
      sortnames = sortnames_static;
    #endif

    sort_count = 0;
    #if ENABLED(SDSORT_GCODE)
      sort_alpha = TERN(SDSORT_REVERSE, AS_REV, AS_FWD);
      sort_folders = SDSORT_FOLDERS;
      //sort_reverse = false;
    #endif
  #endif

  flag.sdprinting = flag.sdprintdone = flag.mounted = flag.saving = flag.logging = false;
  filesize = sdpos = 0;

  TERN_(HAS_MEDIA_SUBCALLS, file_subcall_ctr = 0);

  IF_DISABLED(NO_SD_AUTOSTART, autofile_cancel());

  workDirDepth = 0;
  ZERO(workDirParents);

  #if ALL(HAS_MEDIA, HAS_SD_DETECT)
    SET_INPUT_PULLUP(SD_DETECT_PIN);
  #endif

  #if PIN_EXISTS(SDPOWER)
    OUT_WRITE(SDPOWER_PIN, HIGH); // Power the SD reader
  #endif
}

//
// Get a DOS 8.3 filename in its useful form, e.g., "MYFILE  EXT" => "MYFILE.EXT"
//
char *createFilename(char * const buffer, const dir_t &p) {
  char *pos = buffer;
  for (uint8_t i = 0; i < 11; ++i) {
    if (p.name[i] == ' ') continue;
    if (i == 8) *pos++ = '.';
    *pos++ = p.name[i];
  }
  *pos++ = '\0';
  return buffer;
}

inline bool extIsBIN(char * const ext) {
  return ext && ext[0] == 'B' && ext[1] == 'I' && ext[2] == 'N';
}

//
// Return 'true' if the item is a folder, G-code file or Binary file
//
bool CardReader::is_visible_entity(const dir_t &p OPTARG(CUSTOM_FIRMWARE_UPLOAD, const bool binFiles/*=false*/)) {
  #if DISABLED(CUSTOM_FIRMWARE_UPLOAD)
    constexpr bool binFiles = false;
  #endif

  if ( (p.attributes & (DIR_ATT_HIDDEN | DIR_ATT_VOLUME_ID)) // Hidden, volume label, or part of a long name
    || p.name[0] == DIR_NAME_DELETED                    // Deleted entry
    || p.name[0] == '.'                                 // The '.' and '..' folders
  ) return false;

  flag.filenameIsDir = DIR_IS_SUBDIR(&p);               // We know it's a File or Folder
  setBinFlag(extIsBIN((char *)&p.name[8]));             // List .bin files (a firmware file for flashing)

  return (
    flag.filenameIsDir                                  // All Directories are ok
    || ( binFiles && fileIsBinary())                    // BIN files are accepted
    || (!binFiles && p.name[8] == 'G'
                  && p.name[9] != '~')                  // Non-backup *.G* files are accepted
    #if ENABLED(BINARY_GCODE)
      || (!binFiles && p.name[8] == 'B'
                    && p.name[9] == 'G'
                    && p.name[10] == 'C')               // *.bgcode files are accepted
    #endif
  );
}

//
// Get file/folder info for an item in the working directory by index.
// Menus read items in order, up or down, so go on from the last place read.
// With index -1 read from the start to the end, so nextItem is the count.
//
void CardReader::readItem(const int16_t index) {
  dir_t p;

  // To go back, read entries backward until the item before. (Its long name isn't needed.)
  if (index < nextItem) do {
    if (index < nextItem / 2 || !nextEntry    // Closer to the start, or at the start?
      || !workDir.seekSet(uint32_t(--nextEntry) * sizeof(p)) || workDir.read(&p, sizeof(p)) <= 0
    ) {
      nextItem = nextEntry = 0;
      break;
    }
    if (is_visible_entity(p)) nextItem--;
  } while (index <= nextItem);

  while (workDir.seekSet(uint32_t(nextEntry) * sizeof(p)) && workDir.readDir(&p, longFilename) > 0) {
    nextEntry = workDir.curPosition() / sizeof(p);
    if (is_visible_entity(p) && nextItem++ == index) {
      createFilename(filename, p);
      return;
    }
  }
  nrItems = -1;   // Not found due to a read error? Count again next time.
}

//
// Get file/folder info for an item by name
//
void CardReader::selectByName(MediaFile dir, const char * const match) {
  dir_t p;
  for (uint8_t cnt = 0; dir.readDir(&p, longFilename) > 0; cnt++) {
    if (is_visible_entity(p)) {
      createFilename(filename, p);
      if (strcasecmp(match, filename) == 0) return;
    }
  }
}

/**
 * Recursive method to print all files within a folder in flat
 * DOS 8.3 format. This style of listing is the most compatible
 * with legacy hosts.
 *
 * This method recurses to unlimited depth and lists all G-code
 * files within the given parent. If the hierarchy is very deep
 * this can blow up the stack, so a 'depth' parameter would be a
 * good addition.
 */
void CardReader::printListing(MediaFile parent, const char * const prepend, const uint8_t lsflags
  OPTARG(LONG_FILENAME_HOST_SUPPORT, const char * const prependLong/*=nullptr*/)
) {
  const bool includeTime = TERN0(M20_TIMESTAMP_SUPPORT, TEST(lsflags, LS_TIMESTAMP));
  #if ENABLED(LONG_FILENAME_HOST_SUPPORT)
    const bool includeLong = TEST(lsflags, LS_LONG_FILENAME);
  #endif
  #if ENABLED(CUSTOM_FIRMWARE_UPLOAD)
    const bool binFiles = TEST(lsflags, LS_ONLY_BIN);
  #endif
  UNUSED(lsflags);
  dir_t p;
  while (parent.readDir(&p, longFilename) > 0) {
    if (DIR_IS_SUBDIR(&p)) {

      const size_t lenPrepend = prepend ? strlen(prepend) + 1 : 0;
      // Allocate enough stack space for the full path including / separator
      char path[lenPrepend + SHORT_FILENAME_BYTES];
      if (prepend) { strcpy(path, prepend); path[lenPrepend - 1] = '/'; }
      char * const dosFilename = path + lenPrepend;
      createFilename(dosFilename, p);

      // Get a new directory object using the full path
      // and dive recursively into it.
      MediaFile child; // child.close() in destructor
      if (child.open(&parent, dosFilename, O_READ)) {
        #if ENABLED(LONG_FILENAME_HOST_SUPPORT)
          if (includeLong) {
            // An 8.3 folder has no long name entry, so keep its 8.3 name in the path.
            const char * const dirLongName = longest_filename(dosFilename);
            const size_t lenPrependLong = prependLong ? strlen(prependLong) + 1 : 0;
            // Allocate enough stack space for the full long path including / separator
            char pathLong[lenPrependLong + strlen(dirLongName) + 1];
            if (prependLong) { strcpy(pathLong, prependLong); pathLong[lenPrependLong - 1] = '/'; }
            strcpy(pathLong + lenPrependLong, dirLongName);
            printListing(child, path, lsflags, pathLong);
            continue;
          }
        #endif
        printListing(child, path, lsflags);
      }
      else {
        SERIAL_ECHO_MSG(STR_SD_CANT_OPEN_SUBDIR, dosFilename);
        return;
      }
    }
    else if (is_visible_entity(p OPTARG(CUSTOM_FIRMWARE_UPLOAD, binFiles))) {
      if (prepend) SERIAL_ECHO(prepend, C('/'));
      SERIAL_ECHO(createFilename(filename, p), C(' '), p.fileSize);
      if (includeTime) {
        uint16_t crmodDate = p.lastWriteDate, crmodTime = p.lastWriteTime;
        if (crmodDate < p.creationDate || (crmodDate == p.creationDate && crmodTime < p.creationTime)) {
          crmodDate = p.creationDate;
          crmodTime = p.creationTime;
        }
        SERIAL_ECHOPGM(" 0x", hex_word(crmodDate));
        print_hex_word(crmodTime);
      }
      #if ENABLED(LONG_FILENAME_HOST_SUPPORT)
        if (includeLong) {
          SERIAL_CHAR(' ');
          if (prependLong) SERIAL_ECHO(prependLong, C('/'));
          SERIAL_ECHO(longest_filename());
        }
      #endif
      SERIAL_EOL();
    }
  }
}

//
// List all files on the SD card
//
void CardReader::ls(const uint8_t lsflags/*=0*/) {
  if (flag.mounted) {
    root.rewind();
    printListing(root, nullptr, lsflags);
  }
}

#if ENABLED(PANELDUE)

  //
  // Get the next visible item (folder or G-code file) in a folder.
  // Call dir.rewind() to start from the first item.
  // The long filename buffer is not touched.
  // Return false when there are no more items.
  //
  bool CardReader::nextVisibleItem(MediaFile &dir, char * const dosFilename, bool &isDir) {
    dir_t p;
    while (dir.readDir(&p, nullptr) > 0) {
      if (!is_visible_entity(p)) continue;
      createFilename(dosFilename, p);
      isDir = flag.filenameIsDir;
      return true;
    }
    return false;
  }

#endif // PANELDUE

#if ENABLED(LONG_FILENAME_HOST_SUPPORT)

  //
  // Get a long pretty path based on a DOS 8.3 path
  //
  void CardReader::printLongPath(char * const path) {

    int i, pathLen = path ? strlen(path) : 0;

    //SERIAL_ECHOPGM("Full Path: "); SERIAL_ECHOLN(path);

    // Zero out slashes to make segments
    for (i = 0; i < pathLen; i++) if (path[i] == '/') path[i] = '\0';

    MediaFile diveDir = root; // start from the root for segment 1
    for (i = 0; i < pathLen;) {

      if (path[i] == '\0') i++; // move past a single nul

      char *segment = &path[i]; // The segment after most slashes

      // If a segment is empty (extra-slash) then exit
      if (!segment[0]) break;

      // Go to the next segment
      while (path[++i]) { }

      //SERIAL_ECHOLNPGM("Looking for segment: ", segment);

      // Find the item, setting the long filename
      filename[0] = '\0';
      diveDir.rewind();
      selectByName(diveDir, segment);
      if (strcasecmp(segment, filename) != 0) break; // Not found

      // Print /LongNamePart to serial output or the short name if not available
      SERIAL_CHAR('/');
      SERIAL_ECHO(longest_filename());

      // If the filename was printed then that's it
      if (!flag.filenameIsDir) break;

      //SERIAL_ECHOPGM("Opening dir: "); SERIAL_ECHOLN(segment);

      // Open the sub-item as the new dive parent
      MediaFile dir;
      if (!dir.open(&diveDir, segment, O_READ)) {
        SERIAL_EOL();
        SERIAL_ECHO_START();
        SERIAL_ECHOPGM(STR_SD_CANT_OPEN_SUBDIR, segment);
        break;
      }

      diveDir.close();
      diveDir = dir;

    } // while i<pathLen

    SERIAL_EOL();
  }

  //
  // Get the long name of the file or folder at an 8.3 path, or its 8.3 name
  // if it has no long name. The result is empty if the path isn't found.
  //
  void CardReader::getLongPath(char * const longName, const char * const pathShort, const size_t size) {
    longName[0] = '\0';

    MediaFile diveDir = root; // start from the root for segment 1
    for (const char *path = pathShort;;) {
      while (*path == '/') ++path;

      // Copy out the next segment, which must be an 8.3 name
      const char * const slash = strchr(path, '/');
      const size_t len = slash ? size_t(slash - path) : strlen(path);
      if (!WITHIN(len, 1U, SHORT_FILENAME_BYTES - 1U)) return;
      char segment[SHORT_FILENAME_BYTES];
      strlcpy(segment, path, len + 1);

      // Find the item, setting the long filename
      filename[0] = '\0';
      diveDir.rewind();
      selectByName(diveDir, segment);
      if (strcasecmp(segment, filename) != 0) return; // Not found

      path += len;
      while (*path == '/') ++path;
      if (!*path) break;

      // Open the sub-item as the new dive parent
      MediaFile dir;
      if (!dir.open(&diveDir, segment, O_READ)) return;
      diveDir.close();
      diveDir = dir;
    }

    copyName(longName, longest_filename(), size);
  }

#endif // LONG_FILENAME_HOST_SUPPORT

//
// Copy a name, cutting it between characters if it doesn't fit
//
void CardReader::copyName(char * const dst, const char * const src, const size_t size) {
  const size_t len = strlcpy(dst, src, size);
  #if ENABLED(UTF_FILENAME_SUPPORT)
    if (len >= size) {                                      // Cut short?
      size_t end = size - 1;
      while (end && (uint8_t(src[end]) & 0xC0) == 0x80) --end;  // Back up to the first byte of the cut character
      dst[end] = '\0';
    }
  #else
    UNUSED(len);
  #endif
}

//
// Echo the DOS 8.3 filename (and long filename, if any)
//
void CardReader::printSelectedFilename() {
  if (myfile.isOpen()) {
    char dosFilename[SHORT_FILENAME_BYTES];
    myfile.getDosName(dosFilename);
    SERIAL_ECHO(dosFilename);
    #if ENABLED(LONG_FILENAME_HOST_SUPPORT)
      selectFileByName(dosFilename);
      if (longFilename[0]) SERIAL_ECHO(C(' '), longFilename);
    #endif
  }
  else
    SERIAL_ECHOPGM("(no file)");

  SERIAL_EOL();
}

#if ANY(HAS_SD_DETECT, HAS_USB_FLASH_DRIVE)
  static bool mount_alerted = false; // A media init fail alert is showing
#endif

// State of mount_async()
enum MountState : uint8_t { MOUNT_IDLE, MOUNT_SETTLE, MOUNT_INIT, MOUNT_INIT_LCD };
static MountState mount_state = MOUNT_IDLE;
static MTimeout24 mount_settle_timer;

void CardReader::mount(const bool alert/*=true*/) {
  if (flag.saving) return;  // Don't re-mount while a file is being written (M28)

  mount_state = MOUNT_IDLE; // Cancel mount_async()
  delay(5);

  flag.mounted = false;
  nrItems = -1;
  if (root.isOpen()) root.close();

  const bool driver_init = (
    driver->init(SD_SPI_SPEED, SD_SS_PIN)
    #if PIN_EXISTS(LCD_SDSS) && (LCD_SDSS_PIN != SD_SS_PIN)
      || driver->init(SD_SPI_SPEED, LCD_SDSS_PIN)
    #endif
  );

  mount_finish(driver_init, alert);
}

/**
 * Mount the media in steps, so the main loop isn't blocked while it gets ready.
 * Call on each idle() until it returns true. The result is then in isMounted().
 */
bool CardReader::mount_async(const bool alert) {
  switch (mount_state) {

    case MOUNT_IDLE:
      if (isMounted()) return true;           // Mounted some other way, e.g., M21
      mount_settle_timer.start(500);          // Time for inserted media to settle
      mount_state = MOUNT_SETTLE;
      break;

    case MOUNT_SETTLE:
      if (mount_settle_timer.pending()) break;
      flag.mounted = false;
      nrItems = -1;
      if (root.isOpen()) root.close();
      driver->initStart(SD_SPI_SPEED, SD_SS_PIN);
      mount_state = MOUNT_INIT;
      break;

    case MOUNT_INIT:
    case MOUNT_INIT_LCD: {
      const int8_t result = driver->initStep();
      if (!result) break;
      #if PIN_EXISTS(LCD_SDSS) && (LCD_SDSS_PIN != SD_SS_PIN)
        if (result < 0 && mount_state == MOUNT_INIT) {
          driver->initStart(SD_SPI_SPEED, LCD_SDSS_PIN);
          mount_state = MOUNT_INIT_LCD;
          break;
        }
      #endif
      mount_state = MOUNT_IDLE;
      mount_finish(result > 0, alert);
      return true;
    }
  }
  return false;
}

void CardReader::mount_finish(const bool driver_init, const bool alert) {
  if (!driver_init)
    SERIAL_ECHO_MSG(STR_SD_INIT_FAIL);
  else if (!volume.init(driver))
    SERIAL_WARN_MSG(STR_SD_VOL_INIT_FAIL);
  else if (!root.openRoot(&volume))
    SERIAL_WARN_MSG(STR_SD_OPENROOT_FAIL);
  else {
    flag.mounted = true;
    SERIAL_ECHO_MSG(STR_SD_CARD_OK);
  }

  if (flag.mounted) {
    #if ANY(HAS_SD_DETECT, HAS_USB_FLASH_DRIVE)
      if (mount_alerted) { mount_alerted = false; ui.reset_alert_level(); ui.reset_status(); } // Clear the init fail alert
    #endif
    cdroot();
  }
  else {
    #if ANY(HAS_SD_DETECT, HAS_USB_FLASH_DRIVE)
      if (alert && !marlin.is(MF_INITIALIZING)) {
        mount_alerted = true;
        if (isSDCardSelected())
          LCD_ALERTMESSAGE(MSG_MEDIA_INIT_FAIL_SD);
        else if (isFlashDriveSelected())
          LCD_ALERTMESSAGE(MSG_MEDIA_INIT_FAIL_USB);
        else
          LCD_ALERTMESSAGE(MSG_MEDIA_INIT_FAIL);
      }
    #endif
  }

  ui.refresh();
}

#if MB(FYSETC_CHEETAH, FYSETC_AIO_II)
  #include "../module/stepper.h"
#endif

// Provide a little time for drives to prepare
void CardReader::init() {
  #if HAS_USB_FLASH_DRIVE
    for (uint8_t i = 10; --i;) {
      media_driver_usbFlash.idle();
      hal.watchdog_refresh();
      if (media_driver_usbFlash.isInserted()) break;
      delay(20);
    }
  #endif
}

/**
 * Handle media insertion and removal events
 * based on SD Card detect and/or driver.isInserted()
 *
 * MULTI_VOLUME:
 *  - Track insert/remove for both media drives.
 *  - If the MOUNTED media is removed call release().
 *  - If media is INSERTED when NO MEDIA is mounted, select and mount it.
 */
void CardReader::manage_media() {
  /**
   * Handle device tasks (e.g., USB Drive insert / remove)
   *  - USB Flash Drive needs to run even when not selected.
   *  - SD Card currently has no background tasks.
   */
  //driver->idle();
  #if HAS_USB_FLASH_DRIVE
    //if (!isFlashDriveSelected())
      media_driver_usbFlash.idle();
  #endif

  // No mount, retry or release while the media is being formatted
  if (TERN0(MEDIA_FORMAT, flag.formatting)) return;

  // Prevent re-entry during Marlin::idle
  #if HAS_MULTI_VOLUME
    static bool no_reenter = false;
    if (no_reenter) return;
  #endif

  static MediaPresence prev_stat = MEDIA_BOOT;  // At boot we don't know if media is present or not

  // Live status is based on available media flags
  MediaPresence stat = MediaPresence(
    #if HAS_MULTI_VOLUME
        (isSDCardInserted()     ? INSERT_SD  : 0) // Without SD Detect it's always "inserted"
      | (isFlashDriveInserted() ? INSERT_USB : 0)
    #else
      isInserted() ? INSERT_MEDIA : 0             // Without SD Detect it's always "inserted"
    #endif
  );

  // Retry a failed mount a few times, in case the media wasn't fully seated yet
  constexpr uint8_t mount_retries = 2;
  constexpr millis_t mount_retry_ms = 1000;
  static uint8_t retries_left = mount_retries;
  static MTimeout24 retry_timer;
  if (stat == INSERT_NONE) {
    retries_left = mount_retries;
    mount_state = MOUNT_IDLE;       // Media removed while mounting
  }
  if (retry_timer.pending()) return;

  if (stat == prev_stat) return;    // Already checked and still no change?

  DEBUG_SECTION(cmm, "CardReader::manage_media()", true);
  DEBUG_ECHOLNPGM("Media present: ", prev_stat, " -> ", stat);

  // Without a UI there's no auto-mount or release
  if (!ui.detected()) { DEBUG_ECHOLNPGM("SD: No UI Detected."); return; }

  // Let media insert / remove messages replace an earlier init fail alert
  #if ANY(HAS_SD_DETECT, HAS_USB_FLASH_DRIVE)
    if (mount_alerted) { mount_alerted = false; ui.reset_alert_level(); }
  #endif

  const MediaPresence old_stat = prev_stat,
                      old_real = old_stat == MEDIA_BOOT ? INSERT_NONE : old_stat;
  prev_stat = stat;                 // Change now to prevent re-entry in safe_delay

  #if HAS_MULTI_VOLUME
    const int8_t vdiff = (old_real ^ stat), vadd = vdiff & stat;
  #endif
  const bool did_insert = TERN(HAS_MULTI_VOLUME, vadd, stat) != INSERT_NONE;

  if (did_insert) {                 // Media Inserted

    TERN_(HAS_MULTI_VOLUME, ui.refresh());  // Refresh for insert events without messages

    // Some media is already mounted? Nothing to do.
    if (TERN0(HAS_MULTI_VOLUME, isMounted())) return;

    // Prevent re-entry during the following phases
    TERN_(HAS_MULTI_VOLUME, no_reenter = true);

    // Try to mount the media (but not at boot if SD_IGNORE_AT_STARTUP)
    if (TERN1(SD_IGNORE_AT_STARTUP, old_stat > MEDIA_BOOT)) {
      // If both SD/FD mount simultaneously prefer the default
      #if HAS_MULTI_VOLUME
        #if HAS_USB_FLASH_DRIVE && !DEFAULT_VOLUME_IS(SD_ONBOARD)
          if (vadd & INSERT_USB) selectMediaFlashDrive();
          else if (vadd & INSERT_SD) selectMediaSDCard();
        #else
          if (vadd & INSERT_SD) selectMediaSDCard();
          else if (vadd & INSERT_USB) selectMediaFlashDrive();
        #endif
      #endif
      if (old_stat <= MEDIA_BOOT) {     // Mount at boot before anything else runs
        safe_delay(500);                // Time for inserted media to settle
        mount(!retries_left);           // Alert only on the last try
      }
      else if (!mount_async(!retries_left)) {
        prev_stat = old_stat;           // Still mounting. Continue on the next call.
        TERN_(HAS_MULTI_VOLUME, no_reenter = false);
        return;
      }

      // Not mounted? Leave the status unchanged to try again later
      if (!isMounted() && retries_left) {
        --retries_left;
        retry_timer.start(mount_retry_ms);
        prev_stat = old_stat;
        TERN_(HAS_MULTI_VOLUME, no_reenter = false);
        return;
      }
      retries_left = mount_retries;
    }

    // If the selected media isn't mounted throw an alert in ui.media_changed
    if (!isMounted()) stat = old_real;

    TERN_(RESET_STEPPERS_ON_MEDIA_INSERT, reset_stepper_drivers()); // Workaround for Cheetah bug

    // Re-enable media detection logic
    TERN_(HAS_MULTI_VOLUME, no_reenter = false);
  }
  else if (
    // Media was removed from the device slot
    #if HAS_MULTI_VOLUME
         (isSDCardSelected()     && (vdiff & INSERT_SD))
      || (isFlashDriveSelected() && (vdiff & INSERT_USB))
    #else
      old_real // == INSERT_MEDIA
    #endif
  ) {
    flag.workDirIsRoot = true;          // Return to root on release
    release();
    //TERN_(HAS_MULTI_VOLUME, prev_stat = INSERT_NONE); // HACK to try mounting any remaining media
  }
  else {
    #if HAS_MULTI_VOLUME
      stat = old_real;  // Ignore un-mounted media being ejected
      ui.refresh();     // Refresh for menus that show inserted unmounted media
    #endif
  }

  ui.media_changed(old_stat, stat);     // Update the UI or flag an error

  if (stat == INSERT_NONE) return;      // Exit if no media is present

  // First mount since boot? Load emulated EEPROM and look for PLR file.
  // The first media may be inserted after boot, so don't depend on old_stat.
  static bool first_mount = true;
  // Not during a (host) print, where it could change settings or turn off the bed.
  if (first_mount && isMounted() && !marlin.printJobOngoing() && !marlin.printingIsPaused()) {
    first_mount = false;
    DEBUG_ECHOLNPGM("First mount.");

    // Load settings the first time media is inserted (not just during init)
    TERN_(SDCARD_EEPROM_EMULATION, settings.first_load());

    // Check for PLR file. If found skip other procedures!
    if (TERN0(POWER_LOSS_RECOVERY, recovery.check())) return;
  }

  // Find the newest file and prompt to print it. Skip other procedures!
  if (TERN0(ONE_CLICK_PRINT, one_click_check())) return;

  // On first mount at boot run auto#.g for machine init.
  if (old_stat <= MEDIA_BOOT) {
    // Look for auto0.g on the next idle()
    IF_DISABLED(NO_SD_AUTOSTART, autofile_begin());
  }
}

/**
 * "Release" the media by clearing the 'mounted' flag.
 * Used by M22, "Release Media", manage_media.
 */
void CardReader::release() {
  if (!flag.mounted) return;

  // Card removed while printing? Abort!
  if (isStillPrinting())
    abortFilePrintSoon();
  else
    endFilePrintNow();

  flag.mounted = false;
  flag.workDirIsRoot = true;
  nrItems = -1;
  SERIAL_ECHO_MSG(STR_SD_CARD_RELEASED);

  ui.refresh(); // Update menus that show the media state (M22 / Release Media)
}

#if ENABLED(MEDIA_FORMAT)

  /**
   * Format the selected media as one FAT32 partition, and mount it.
   * Works on media that doesn't mount. Return true if the format worked.
   */
  bool CardReader::format() {
    release();

    // The format calls idle() between its writes. Keep manage_media() from mounting
    // (and so restarting the driver and reusing the cache) until it is done.
    mount_state = MOUNT_IDLE;
    flag.formatting = true;
    auto done = [](const bool ok) { flag.formatting = false; return ok; };

    const bool driver_init = (
      driver->init(SD_SPI_SPEED, SD_SS_PIN)
      #if PIN_EXISTS(LCD_SDSS) && (LCD_SDSS_PIN != SD_SS_PIN)
        || driver->init(SD_SPI_SPEED, LCD_SDSS_PIN)
      #endif
    );
    if (!driver_init) { SERIAL_ECHO_MSG(STR_SD_INIT_FAIL); return done(false); }

    // The volume's block cache is free while the media is released
    cache_t * const cache = volume.cacheClear();
    if (!cache) { SERIAL_ECHO_MSG(STR_SD_INIT_FAIL); return done(false); }

    SERIAL_ECHO_MSG("Formatting media...");
    FSTR_P const err = format_fat32(driver, cache->data, []{ marlin.idle(true); });
    if (err) { SERIAL_ERROR_MSG("Format failed: ", err); return done(false); }
    SERIAL_ECHO_MSG("Media formatted.");
    // The settings file went with everything else
    TERN_(SDCARD_EEPROM_EMULATION, SERIAL_ECHO_MSG("Settings are no longer stored. Use M500 to store them again."));

    done(true);
    mount();
    return isMounted();
  }

#endif // MEDIA_FORMAT

/**
 * Open a G-code file and set Marlin to start processing it.
 * Enqueues M23 and M24 commands to initiate a media print.
 */
void CardReader::openAndPrintFile(const char *name) {
  char cmd[4 + strlen(name) + 1 + 3 + 1]; // Room for "M23 ", filename, "\n", "M24", and null
  msprintf_P(cmd, M23_STR, name);
  for (char *c = &cmd[4]; *c; c++) *c = tolower(*c);
  strcat_P(cmd, PSTR("\nM24"));
  queue.inject(cmd);
}

/**
 * Start or resume a media print by setting the sdprinting flag.
 * The file browser pre-sort is also purged to free up memory,
 * since you cannot browse files during active printing.
 * Used by M24 and anywhere Start / Resume applies.
 */
void CardReader::startOrResumeFilePrinting() {
  if (isMounted()) {
    flag.sdprinting = true;
    flag.sdprintdone = false;
    TERN_(SD_RESORT, flush_presort());
  }
}

//
// Run tasks upon finishing or aborting a file print.
//
void CardReader::endFilePrintNow(TERN_(SD_RESORT, const bool re_sort/*=false*/)) {
  TERN_(ADVANCED_PAUSE_FEATURE, paused_for_filament_change = 0);
  TERN_(DWIN_CREALITY_LCD, hmiFlag.print_finish = flag.sdprinting);
  flag.abort_sd_printing = false;
  if (isFileOpen()) myfile.close();
  TERN_(BINARY_GCODE, flag.bgcode = false);
  TERN_(SD_RESORT, if (re_sort) presort());
}

void CardReader::abortFilePrintNow(TERN_(SD_RESORT, const bool re_sort/*=false*/)) {
  flag.sdprinting = flag.sdprintdone = false;
  endFilePrintNow(TERN_(SD_RESORT, re_sort));
}

/**
 * Open a log file for writing, if possible.
 * Used by G-code M928 <path>.
 */
void CardReader::openLogFile(const char * const path) {
  flag.logging = DISABLED(SDCARD_READONLY);
  IF_DISABLED(SDCARD_READONLY, openFileWrite(path));
}

//
// Get the root-relative DOS path of the selected file
//
void CardReader::getAbsFilenameInCWD(char *dst) {
  *dst++ = '/';
  uint8_t cnt = 1;

  auto appendAtom = [&](MediaFile &file) {
    file.getDosName(dst);
    while (*dst && cnt < MAXPATHNAMELENGTH) { dst++; cnt++; }
    if (cnt < MAXPATHNAMELENGTH) { *dst = '/'; dst++; cnt++; }
  };

  for (uint8_t i = 0; i < workDirDepth; ++i)                // Loop down to current work dir
    appendAtom(workDirParents[i]);

  if (cnt < MAXPATHNAMELENGTH - (SHORT_FILENAME_BYTES) - 1) { // Leave room for filename and nul
    appendAtom(myfile);
    --dst;
  }
  *dst = '\0';
}

//
// Print "open failed, File: : <filename>.\n" to serial
//
void openFailed(const char * const fname) {
  SERIAL_ECHOLNPGM(STR_SD_OPEN_FILE_FAIL, fname, ".");
}

//
// Print "echo: Now doing/fresh file: <filepath>\n" to all serial ports
//
void announceOpen(const uint8_t doing, const char * const path) {
  if (doing) {
    PORT_REDIRECT(SerialMask::All);
    SERIAL_ECHO_START();
    SERIAL_ECHOLN(F("Now "), doing == 1 ? F("doing") : F("fresh"), F(" file: "), path);
  }
}

//
// Select the file just opened, to get its names and flags.
// With LONG_FILENAME_WRITE_SUPPORT it may have been opened by its long name.
//
static void selectOpenedFile(MediaFile &file, const char * const fname) {
  #if ENABLED(LONG_FILENAME_WRITE_SUPPORT)
    char dosFilename[SHORT_FILENAME_BYTES];
    file.getDosName(dosFilename);
    card.selectFileByName(dosFilename);
  #else
    UNUSED(file);
    card.selectFileByName(fname);
  #endif
}

/**
 * Open a file by DOS path for read
 * The 'subcall_type' flag indicates...
 *   - 0 : Standard open from host or user interface.
 *   - 1 : (file open) Opening a new sub-procedure.
 *   - 1 : (no file open) Opening a macro (M98).
 *   - 2 : Resuming from a sub-procedure
 */
void CardReader::openFileRead(const char * const path, const uint8_t subcall_type/*=0*/) {
  if (!isMounted()) return openFailed(path);

  switch (subcall_type) {
    case 0:      // Starting a new print. "Now fresh file: ..."
      announceOpen(2, path);
      TERN_(HAS_MEDIA_SUBCALLS, file_subcall_ctr = 0);
      break;

    #if HAS_MEDIA_SUBCALLS

      case 1:      // Starting a sub-procedure

        // With no file is open it's a simple macro. "Now doing file: ..."
        if (!isFileOpen()) { announceOpen(1, path); break; }

        // Too deep? The firmware has to bail.
        if (file_subcall_ctr > SD_PROCEDURE_DEPTH - 1) {
          SERIAL_ERROR_MSG("Exceeded max SUBROUTINE depth:", SD_PROCEDURE_DEPTH);
          marlin.kill(GET_TEXT_F(MSG_KILL_SUBCALL_OVERFLOW));
          return;
        }

        // Store current filename (based on workDirParents) and position
        getAbsFilenameInCWD(proc_filenames[file_subcall_ctr]);
        filespos[file_subcall_ctr] = sdpos;

        // For sub-procedures say 'SUBROUTINE CALL target: "..." parent: "..." pos12345'
        SERIAL_ECHO_MSG("SUBROUTINE CALL target:\"", path, "\" parent:\"", proc_filenames[file_subcall_ctr], "\" pos", sdpos);
        file_subcall_ctr++;
        break;

      case 2:      // Resuming previous file after sub-procedure
        SERIAL_ECHO_MSG("END SUBROUTINE");
        break;

    #endif
  }

  abortFilePrintNow();

  MediaFile *diveDirPtr;
  const char * const fname = diveToFile(true, diveDirPtr, path);
  if (!fname) return openFailed(path);

  if (myfile.open(diveDirPtr, fname, O_READ)) {
    filesize = myfile.fileSize();
    sdpos = 0;

    #if ENABLED(BINARY_GCODE)
      if (BGCodeReader::is_bgcode(myfile)) {
        const char * const error = BGCodeReader::open(myfile);
        if (error) {
          SERIAL_ERROR_MSG("Binary G-code: ", error);
          myfile.close();
          return openFailed(fname);
        }
        flag.bgcode = true;
        filesize = BGCodeReader::size();  // The decoded G-code size, for the index and progress
      }
    #endif

    { // Don't remove this block, as the PORT_REDIRECT is a RAII
      PORT_REDIRECT(SerialMask::All);
      SERIAL_ECHOLNPGM(STR_SD_FILE_OPENED, fname, STR_SD_SIZE, filesize);
      SERIAL_ECHOLNPGM(STR_SD_FILE_SELECTED);
    }

    selectOpenedFile(myfile, fname);
    ui.set_status(longest_filename(fname));
  }
  else
    openFailed(fname);
}

//
// Print "Writing to file: <filename>\n" to serial
//
inline void echo_write_to_file(const char * const fname) {
  SERIAL_ECHOLNPGM(STR_SD_WRITE_TO_FILE, fname);
}

//
// Open a file by DOS path for write
//
void CardReader::openFileWrite(const char * const path) {
  if (!isMounted()) return;

  announceOpen(2, path);
  TERN_(HAS_MEDIA_SUBCALLS, file_subcall_ctr = 0);

  abortFilePrintNow();

  MediaFile *diveDirPtr;
  const char * const fname = diveToFile(false, diveDirPtr, path);
  if (!fname) return openFailed(path);

  #if DISABLED(SDCARD_READONLY)
    if (myfile.open(diveDirPtr, fname, O_CREAT | O_APPEND | O_WRITE | O_TRUNC)) {
      flag.saving = true;
      selectOpenedFile(myfile, fname);
      TERN_(EMERGENCY_PARSER, emergency_parser.disable());
      echo_write_to_file(fname);
      ui.set_status(fname);
      return;
    }
  #endif

  openFailed(fname);
}

/**
 * Check if a file exists by absolute or workDir-relative path
 * If the file exists, the long name can also be fetched.
 */
bool CardReader::fileExists(const char * const path) {
  if (!isMounted()) return false;

  DEBUG_ECHOLNPGM("fileExists: ", path);

  // Dive to the file's directory and get the base name
  MediaFile *diveDirPtr = nullptr;
  const char * const fname = diveToFile(false, diveDirPtr, path);
  if (!fname) return false;

  // Get the longname of the checked file
  //diveDirPtr->rewind();
  //selectByName(*diveDirPtr, fname);
  //diveDirPtr->close();

  // Try to open the file and return the result
  MediaFile tmpFile;
  const bool success = tmpFile.open(diveDirPtr, fname, O_READ);
  if (success) tmpFile.close();
  return success;
}

//
// Delete a file by name in the working directory
//
void CardReader::removeFile(const char * const name) {
  if (!isMounted()) return;

  //abortFilePrintNow();

  MediaFile *itsDirPtr;
  const char * const fname = diveToFile(false, itsDirPtr, name);
  if (!fname) return;

  #if ENABLED(SDCARD_READONLY)
    SERIAL_ECHOLNPGM("Deletion failed (read-only), File: ", fname, ".");
  #else
    if (myfile.remove(itsDirPtr, fname)) {
      SERIAL_ECHOLNPGM("File deleted:", fname);
      sdpos = 0;
      TERN_(SDCARD_SORT_ALPHA, presort());
    }
    else
      SERIAL_ECHOLNPGM("Deletion failed, File: ", fname, ".");
  #endif
}

void CardReader::report_status(TERN_(QUIETER_AUTO_REPORT_SD_STATUS, const bool isauto/*=false*/)) {
  const bool has_job = isStillPrinting() || isPaused();

  #if ENABLED(QUIETER_AUTO_REPORT_SD_STATUS)
    static uint32_t old_sdpos = 0;
    if (!has_job) old_sdpos = 0;
    if (isauto && sdpos == old_sdpos) return;
    if (has_job) old_sdpos = sdpos;
  #endif

  if (has_job)
    SERIAL_ECHOLN(F(STR_SD_PRINTING_BYTE), sdpos, C('/'), filesize);
  else
    SERIAL_ECHOLNPGM(STR_SD_NOT_PRINTING);
}

//
// Write a command to the log file
//
void CardReader::write_command(char * const buf) {
  char *begin = buf,
       *npos = nullptr,
       *end = buf + strlen(buf) - 1;

  myfile.writeError = false;
  if ((npos = strchr(buf, 'N'))) {
    begin = strchr(npos, ' ') + 1;
    end = strchr(npos, '*') - 1;
  }
  end[1] = '\r';
  end[2] = '\n';
  end[3] = '\0';
  myfile.write(begin);

  if (myfile.writeError) SERIAL_ERROR_MSG(STR_SD_ERR_WRITE_TO_FILE);
}

#if DISABLED(NO_SD_AUTOSTART)
  /**
   * Run all the auto#.g files. Called:
   * - On boot after successful card init.
   * - From the LCD command to Run Auto Files
   */
  void CardReader::autofile_begin() {
    autofile_index = 1;
    (void)autofile_check();
  }

  /**
   * Run the next auto#.g file. Called:
   *   - On boot after successful card init
   *   - After finishing the previous auto#.g file
   *   - From the LCD command to begin the auto#.g files
   *
   * Return 'true' if an auto file was started
   */
  bool CardReader::autofile_check() {
    if (!autofile_index) return false;

    if (!isMounted())
      mount();
    else if (ENABLED(SDCARD_EEPROM_EMULATION))
      settings.first_load();

    // Don't run auto#.g when a PLR file exists
    if (isMounted() && TERN1(POWER_LOSS_RECOVERY, !recovery.valid())) {
      char autoname[10];
      msprintf_P(autoname, PSTR("/auto%c.g"), '0' + autofile_index - 1);
      if (fileExists(autoname)) {
        cdroot();
        openAndPrintFile(autoname);
        autofile_index++;
        return true;
      }
    }
    autofile_cancel();
    return false;
  }
#endif

#if ENABLED(ONE_CLICK_PRINT)

  /**
   * Select the newest file and ask the user if they want to print it.
   */
  bool CardReader::one_click_check() {
    // Don't proceed if an EEPROM error needs a response
    #if ENABLED(EEPROM_SETTINGS) && NONE(EEPROM_AUTO_INIT, EEPROM_INIT_NOW)
      if (settings.eeprom_status() != ERR_EEPROM_NOERR) return false;
    #endif

    // Don't prompt before the touch screen is calibrated
    #if ENABLED(TOUCH_SCREEN_CALIBRATION)
      if (touch_calibration.need_calibration()) return false;
    #endif

    const bool found = selectNewestFile();    // Changes the current workDir if found
    if (found) {
      //SERIAL_ECHO_MSG(" OCP File: ", longest_filename(), "\n");
      //ui.init();
      one_click_print();                      // Restores workDir to root (eventually)
    }
    return found;
  }

  /**
   * Recurse the entire directory to find the newest file.
   * This may take a very long time so watch out for watchdog reset.
   * It may be best to only look at root for reasonable boot and mount times.
   */
  void CardReader::diveToNewestFile(MediaFile parent, uint32_t &compareDateTime, MediaFile &outdir, char * const outname) {
    // Iterate the given parent dir
    parent.rewind();
    for (dir_t p; parent.readDir(&p, longFilename) > 0;) {

      // Skip hidden items, e.g., macOS .Spotlight-V100 and .fseventsd
      if (p.attributes & DIR_ATT_HIDDEN) continue;

      // If the item is a dir, recurse into it
      if (DIR_IS_SUBDIR(&p)) {
        // Get the name of the dir for opening
        char dirname[SHORT_FILENAME_BYTES];
        createFilename(dirname, p);

        // Open the item in a new MediaFile
        MediaFile child; // child.close() in destructor
        if (child.open(&parent, dirname, O_READ))
          diveToNewestFile(child, compareDateTime, outdir, outname);
      }
      else if (is_visible_entity(p)) {
        // Get the newer of the modified/created date and time
        const uint32_t modDateTime = uint32_t(p.lastWriteDate) << 16 | p.lastWriteTime,
                    createDateTime = uint32_t(p.creationDate) << 16 | p.creationTime,
                     newerDateTime = _MAX(modDateTime, createDateTime);
        // If a newer item is found overwrite the outdir and outname
        if (newerDateTime > compareDateTime) {
          compareDateTime = newerDateTime;
          outdir = parent;
          createFilename(outname, p);
        }
      }
    }
  }

  /**
   * Recurse the entire directory to find the newest file.
   * Make the found file the current selection.
   */
  bool CardReader::selectNewestFile() {
    uint32_t dateTimeStorage = 0;
    MediaFile foundDir;
    char foundName[SHORT_FILENAME_BYTES];
    foundName[0] = '\0';

    diveToNewestFile(root, dateTimeStorage, foundDir, foundName);

    if (foundName[0]) {
      workDir = foundDir;
      nrItems = -1;
      workDir.rewind();
      selectByName(workDir, foundName);
      //workDir.close(); // Not needed?
      return true;
    }
    return false;
  }

#endif // ONE_CLICK_PRINT

//
// Close the working file.
//
void CardReader::closefile(const bool store_location/*=false*/) {
  myfile.sync();
  myfile.close();
  flag.saving = flag.logging = false;
  TERN_(BINARY_GCODE, flag.bgcode = false);
  sdpos = 0;

  #if DISABLED(SDCARD_READONLY)
    TERN_(EMERGENCY_PARSER, emergency_parser.enable());
  #endif

  if (store_location) {
    // TODO: Store printer state, filename, position
    // for continuing a stopped print.
  }
}

//
// Get info for a file in the working directory by index
//
void CardReader::selectFileByIndex(const int16_t nr) {
  #if ENABLED(SDSORT_CACHE_NAMES)
    if (nr < sort_count) {
      strcpy(filename, sortshort[nr]);
      strcpy(longFilename, sortnames[nr]);
      TERN_(HAS_FOLDER_SORTING, flag.filenameIsDir = IS_DIR(nr));
      char *ext = strrchr(filename, '.');
      setBinFlag(extIsBIN(ext ? ext + 1 : nullptr));
      return;
    }
  #endif
  if (nr < get_num_items()) readItem(nr);
  hal.watchdog_refresh(); // Prevent watchdog reset in long listings
}

//
// Get info for a file in the working directory by DOS name
//
void CardReader::selectFileByName(const char * const match) {
  #if ENABLED(SDSORT_CACHE_NAMES)
    for (int16_t nr = 0; nr < sort_count; nr++) {
      const char *name = sortshort[nr];
      if (strcasecmp(match, name) == 0) {
        strcpy(filename, name);
        strcpy(longFilename, sortnames[nr]);
        TERN_(HAS_FOLDER_SORTING, flag.filenameIsDir = IS_DIR(nr));
        char *ext = strrchr(filename, '.');
        setBinFlag(extIsBIN(ext ? ext + 1 : nullptr));
        return;
      }
    }
  #endif
  workDir.rewind();
  selectByName(workDir, match);
}

/**
 * Dive to the given DOS 8.3 file path, with optional echo of the dive paths.
 *
 * On entry:
 *  - The workDir points to the last-set navigation target by cd, cdup, cdroot, or diveToFile(true, ...)
 *
 * On exit:
 *  - Your curDir pointer contains an MediaFile reference to the file's directory.
 *  - If update_cwd was 'true' the workDir now points to the file's directory.
 *
 * Returns a pointer to the last segment (filename) of the given DOS 8.3 path.
 * On exit, inDirPtr contains an MediaFile reference to the file's directory.
 *
 * A nullptr result indicates an unrecoverable error.
 *
 * NOTE: End the path with a slash to dive to a folder. In this case the
 *       returned filename will be blank (points to the end of the path).
 */
const char* CardReader::diveToFile(const bool update_cwd, MediaFile* &inDirPtr, const char * const path, const bool echo/*=false*/) {
  DEBUG_SECTION(est, "diveToFile", true);

  nrItems = -1; // The caller may add or delete a file, or change the workDir

  // Track both parent and subfolder
  static MediaFile newDir1, newDir2;
  MediaFile *sub = &newDir1, *startDirPtr;

  // Parsing the path string
  const char *atom_ptr = path;

  DEBUG_ECHOLNPGM(" path = '", path, "'");

  if (path[0] == '/') {               // Starting at the root directory?
    inDirPtr = &root;
    atom_ptr++;
    DEBUG_ECHOLNPGM(" CWD to root: ", hex_address(inDirPtr));
    if (update_cwd) workDirDepth = 0; // The cwd can be updated for the benefit of sub-programs
  }
  else
    inDirPtr = &workDir;              // Dive from workDir (as set by the UI)

  startDirPtr = inDirPtr;

  DEBUG_ECHOLNPGM(" startDirPtr = ", hex_address(startDirPtr));

  while (atom_ptr) {
    // Find next subdirectory delimiter
    const char * const name_end = strchr(atom_ptr, '/');

    // Last atom in the path? Item found.
    if (name_end <= atom_ptr) break;

    // Isolate the next subitem name
    const uint8_t len = name_end - atom_ptr;
    char dosSubdirname[len + 1];
    strlcpy(dosSubdirname, atom_ptr, len + 1);

    if (echo) SERIAL_ECHOLN(dosSubdirname);

    DEBUG_ECHOLNPGM(" sub = ", hex_address(sub));

    // Open inDirPtr (closing first)
    sub->close();
    if (!sub->open(inDirPtr, dosSubdirname, O_READ)) {
      openFailed(dosSubdirname);
      atom_ptr = nullptr;
      break;
    }

    // Close inDirPtr if not at starting-point
    if (inDirPtr != startDirPtr) {
      DEBUG_ECHOLNPGM(" closing inDirPtr: ", hex_address(inDirPtr));
      inDirPtr->close();
    }

    // inDirPtr now subDir
    inDirPtr = sub;
    DEBUG_ECHOLNPGM(" inDirPtr = sub: ", hex_address(inDirPtr));

    // Update workDirParents and workDirDepth
    if (update_cwd) {
      DEBUG_ECHOLNPGM(" update_cwd");
      if (workDirDepth < MAX_DIR_DEPTH)
        workDirParents[workDirDepth++] = *inDirPtr;
    }

    // Point sub at the other scratch object
    sub = (inDirPtr != &newDir1) ? &newDir1 : &newDir2;
    DEBUG_ECHOLNPGM(" swapping sub = ", hex_address(sub));

    // Next path atom address
    atom_ptr = name_end + 1;
  }

  if (update_cwd) {
    workDir = *inDirPtr;
    DEBUG_ECHOLNPGM(" final workDir = ", hex_address(inDirPtr));
    flag.workDirIsRoot = (workDirDepth == 0);
    TERN_(SDCARD_SORT_ALPHA, presort());
  }

  DEBUG_ECHOLNPGM(" returning string ", atom_ptr ?: "nullptr");
  return atom_ptr;
}

//
// Change the working directory to the given sub-path
//
void CardReader::cd(const char * relpath) {
  MediaFile newDir, *parent = &getWorkDir();

  if (newDir.open(parent, relpath, O_READ)) {
    workDir = newDir;
    flag.workDirIsRoot = false;
    if (workDirDepth < MAX_DIR_DEPTH)
      workDirParents[workDirDepth++] = workDir;
    nrItems = -1;
    TERN_(SDCARD_SORT_ALPHA, presort());
  }
  else
    SERIAL_ECHO_MSG(STR_SD_CANT_ENTER_SUBDIR, relpath);
}

//
// Change the working directory to its parent
//
int8_t CardReader::cdup() {
  if (workDirDepth > 0) {                                               // At least 1 dir has been saved
    nrItems = -1;
    workDir = --workDirDepth ? workDirParents[workDirDepth - 1] : root; // Use parent, or root if none
    TERN_(SDCARD_SORT_ALPHA, presort());
  }
  if (!workDirDepth) flag.workDirIsRoot = true;
  return workDirDepth;
}

//
// Change the working directory to the volume root
//
void CardReader::cdroot() {
  workDir = root;
  flag.workDirIsRoot = true;
  workDirDepth = 0;
  nrItems = -1;
  TERN_(SDCARD_SORT_ALPHA, presort());
}

#if ENABLED(SDCARD_SORT_ALPHA)

  /**
   * Get the name of a file in the working directory by sort-index
   */
  void CardReader::selectFileByIndexSorted(const int16_t nr) {
    selectFileByIndex(SortFlag(TERN1(SDSORT_GCODE, sort_alpha != AS_OFF)) && (nr < sort_count) ? sort_order[nr] : nr);
  }

  #if ENABLED(SDSORT_USES_RAM)
    #define SET_SORTNAME(I) copyName(sortnames[I], longest_filename(), SORTED_LONGNAME_STORAGE)
    #if ENABLED(SDSORT_CACHE_NAMES)
      // When caching also store the short name, since
      // we're replacing the selectFileByIndex() behavior.
      #define SET_SORTSHORT(I) strlcpy(sortshort[I], filename, SORTED_SHORTNAME_STORAGE)
    #else
      #define SET_SORTSHORT(I) NOOP
    #endif
  #endif // SDSORT_USES_RAM

  /**
   * Read all the files and produce a sort key
   *
   * We can do this in 3 ways...
   *  - Minimal RAM: Read two filenames at a time sorting along...
   *  - Some RAM: Buffer the directory just for this sort
   *  - Most RAM: Buffer the directory and return filenames from RAM
   */
  void CardReader::presort() {
    // Throw away old sort index
    flush_presort();

    int16_t fileCnt = get_num_items();

    // Sorting may be turned off
    if (TERN0(SDSORT_GCODE, sort_alpha == AS_OFF)) return;

    // If there are files, sort up to the limit
    if (fileCnt > 0) {

      // Never sort more than the max allowed
      // If you use folders to organize, 20 may be enough
      NOMORE(fileCnt, int16_t(SDSORT_LIMIT));

      // Sort order is always needed. May be static or dynamic.
      TERN_(SDSORT_DYNAMIC_RAM, sort_order = new uint8_t[fileCnt]);

      // Use RAM to store the entire directory during pre-sort.
      // SDSORT_LIMIT should be set to prevent over-allocation.
      #if ENABLED(SDSORT_USES_RAM)

        // If using dynamic ram for names, allocate on the heap.
        #if ENABLED(SDSORT_CACHE_NAMES)
          #if ENABLED(SDSORT_DYNAMIC_RAM)
            sortshort = new char[fileCnt][SORTED_SHORTNAME_STORAGE];
            sortnames = new char[fileCnt][SORTED_LONGNAME_STORAGE];
          #endif
        #elif ENABLED(SDSORT_USES_STACK)
          char sortnames[fileCnt][SORTED_LONGNAME_STORAGE];
        #endif

        // Folder sorting needs 1 bit per entry for flags.
        #if HAS_FOLDER_SORTING
          #if ENABLED(SDSORT_DYNAMIC_RAM)
            isDir = new uint8_t[(fileCnt + 7) >> 3];  // Allocate space with 'new'
          #elif ENABLED(SDSORT_USES_STACK)
            uint8_t isDir[(fileCnt + 7) >> 3];        // Use stack in this scope
          #endif
        #endif

      #endif // SDSORT_USES_RAM

      if (fileCnt > 1) {

        // Init sort order.
        for (int16_t i = 0; i < fileCnt; i++) {
          sort_order[i] = uint8_t(i);
          // If using RAM then read all filenames now.
          #if ENABLED(SDSORT_USES_RAM)
            selectFileByIndex(i);
            SET_SORTNAME(i);
            SET_SORTSHORT(i);
            //char out[30];
            //sprintf_P(out, PSTR("---- %i %s %s"), i, flag.filenameIsDir ? "D" : " ", sortnames[i]);
            //SERIAL_ECHOLN(out);
            #if HAS_FOLDER_SORTING
              const uint16_t bit = i & 0x07, ind = i >> 3;
              if (bit == 0) isDir[ind] = 0x00;
              if (flag.filenameIsDir) SBI(isDir[ind], bit);
            #endif
          #endif
        }

        #if ENABLED(SDSORT_QUICK)
        {
          auto sort_cmp_files = [&](const int16_t o1, const int16_t o2) -> bool {
            #if DISABLED(SDSORT_USES_RAM)
              char name1[LONG_FILENAME_BYTES];
              selectFileByIndex(o1);
              strcpy(name1, longest_filename());
              #if HAS_FOLDER_SORTING
                const bool dir1 = flag.filenameIsDir;
              #endif
              selectFileByIndex(o2);
              const char *name2 = longest_filename();
              #if HAS_FOLDER_SORTING
                const bool dir2 = flag.filenameIsDir;
              #endif
            #else
              #if HAS_FOLDER_SORTING
                const bool dir1 = IS_DIR(o1), dir2 = IS_DIR(o2);
              #endif
              const char *name1 = sortnames[o1], *name2 = sortnames[o2];
            #endif

            #if ENABLED(SDSORT_GCODE)
              if (sort_folders && dir1 != dir2)
                return (sort_folders > 0) ? !dir1 : dir1;
            #elif SDSORT_FOLDERS
              if (dir1 != dir2)
                return (SDSORT_FOLDERS > 0) ? !dir1 : dir1;
            #endif

            const bool sort = strcasecmp(name1, name2) < 0,
                       reversed = TERN(SDSORT_GCODE, sort_alpha == AS_REV, ENABLED(SDSORT_REVERSE));

            return reversed ? !sort : sort;
          };

          auto partition = [&](uint8_t* arr, int16_t low, int16_t high) -> int16_t {
            int16_t pivotIndex = arr[high];
            int16_t i = (low - 1);

            for (int16_t j = low; j < high; j++) {
              if (sort_cmp_files(arr[j], pivotIndex)) {
                i++;
                uint8_t temp = arr[i];
                arr[i] = arr[j];
                arr[j] = temp;
              }
            }
            // Manual swap
            uint8_t temp = arr[i + 1];
            arr[i + 1] = arr[high];
            arr[high] = temp;
            return (i + 1);
          };

          // Quick Sort
          int16_t stack[SDSORT_LIMIT + 1];
          int16_t top = -1; // Initialize top of stack

          int16_t low = 0, high = fileCnt - 1;

          // Push initial values to the stack
          stack[++top] = low;
          stack[++top] = high;

          // Pop from stack while not empty
          while (top >= 0) {
            high = stack[top--];
            low = stack[top--];

            // Set pivot element at correct position
            const int16_t pivot = partition(sort_order, low, high);

            // If elements are on left side, push to stack
            if (pivot - 1 > low) {
              stack[++top] = low;
              stack[++top] = pivot - 1;
            }
            // If elements are on right side, push to stack
            if (pivot + 1 < high) {
              stack[++top] = pivot + 1;
              stack[++top] = high;
            }
          }

        }
        #else
        {
          #if DISABLED(SDSORT_USES_RAM)
            // By default re-read the names from SD for every compare, retaining two
            // filenames at a time. This is very slow but is safest and uses minimal RAM.
            char name1[LONG_FILENAME_BYTES];
          #endif

          // Bubble Sort
          for (int16_t i = fileCnt; --i;) {
            bool didSwap = false;
            int16_t o1 = sort_order[0];
            #if DISABLED(SDSORT_USES_RAM)
              // By default re-read the names from SD for every compare
              // retaining only two filenames at a time. This is very
              // slow but is safest and uses minimal RAM.
              selectFileByIndex(o1);             // Pre-fetch the first entry and save it
              strcpy(name1, longest_filename()); // so the loop only needs one fetch
              #if HAS_FOLDER_SORTING
                bool dir1 = flag.filenameIsDir;
              #endif
              if ((i & 0x7) == 7) hal.watchdog_refresh();
            #endif

            for (int16_t j = 0; j < i; ++j) {
              const int16_t o2 = sort_order[j + 1];

              // Compare names from the array or just the two buffered names
              auto _sort_cmp_file = [](char * const n1, char * const n2) -> bool {
                const bool sort = strcasecmp(n1, n2) > 0;
                return (TERN(SDSORT_GCODE, sort_alpha == AS_REV, ENABLED(SDSORT_REVERSE))) ? !sort : sort;
              };
              #if ENABLED(SDSORT_USES_RAM)
                #define _SORT_CMP_FILE() _sort_cmp_file(sortnames[o1], sortnames[o2])
              #else
                #define _SORT_CMP_FILE() _sort_cmp_file(name1, name2)
              #endif

              #if HAS_FOLDER_SORTING
                #if ENABLED(SDSORT_USES_RAM)
                  // Folder sorting needs an index and bit to test for folder-ness.
                  #define _SORT_CMP_DIR(fs) (IS_DIR(o1) == IS_DIR(o2) ? _SORT_CMP_FILE() : IS_DIR(fs > 0 ? o1 : o2))
                #else
                  #define _SORT_CMP_DIR(fs) ((dir1 == flag.filenameIsDir) ? _SORT_CMP_FILE() : (fs > 0 ? dir1 : !dir1))
                #endif
              #endif

              // The most economical method reads names as-needed
              // throughout the loop. Slow if there are many.
              #if DISABLED(SDSORT_USES_RAM)
                selectFileByIndex(o2);
                const bool dir2 = flag.filenameIsDir;
                char * const name2 = longest_filename(); // Use the string in-place
                if ((i & 0x7) == 7) hal.watchdog_refresh();
              #endif

              // Sort the current pair according to settings.
              if (
                #if HAS_FOLDER_SORTING
                  #if ENABLED(SDSORT_GCODE)
                    sort_folders ? _SORT_CMP_DIR(sort_folders) : _SORT_CMP_FILE()
                  #else
                    _SORT_CMP_DIR(SDSORT_FOLDERS)
                  #endif
                #else
                  _SORT_CMP_FILE()
                #endif
              ) {
                // Reorder the index, indicate that sorting happened
                // Note that the next o1 will be the current o1. No new fetch needed.
                sort_order[j] = o2;
                sort_order[j + 1] = o1;
                didSwap = true;
              }
              else {
                // The next o1 is the current o2. No new fetch needed.
                o1 = o2;
                #if DISABLED(SDSORT_USES_RAM)
                  TERN_(HAS_FOLDER_SORTING, dir1 = dir2);
                  strcpy(name1, name2);
                #endif
              }
            }
            if (!didSwap) break;
          }
        }
        #endif // Bubble Sort

        // Using RAM but not keeping names around
        #if ALL(HAS_FOLDER_SORTING, SDSORT_DYNAMIC_RAM) && DISABLED(SDSORT_CACHE_NAMES)
          delete [] isDir;
        #endif
      }
      else {
        sort_order[0] = uint8_t(0);
        #if ENABLED(SDSORT_CACHE_NAMES)
          #if ENABLED(SDSORT_DYNAMIC_RAM)
            sortnames = new char[1][SORTED_LONGNAME_STORAGE];
            sortshort = new char[1][SORTED_SHORTNAME_STORAGE];
          #endif
          selectFileByIndex(0);
          SET_SORTNAME(0);
          SET_SORTSHORT(0);
          #if ALL(HAS_FOLDER_SORTING, SDSORT_DYNAMIC_RAM)
            isDir = new uint8_t[1];
            isDir[0] = flag.filenameIsDir;
          #endif
        #endif
      }

      sort_count = fileCnt;
    }
  }

  void CardReader::flush_presort() {
    if (sort_count > 0) {
      #if ENABLED(SDSORT_DYNAMIC_RAM)
        delete [] sort_order;
        #if ENABLED(SDSORT_CACHE_NAMES)
          delete [] sortshort;
          delete [] sortnames;
        #endif
      #endif
      sort_count = 0;
    }
  }

#endif // SDCARD_SORT_ALPHA

//
// Return the count of visible items in the working directory.
//
int16_t CardReader::get_num_items() {
  if (!isMounted()) return 0;
  if (nrItems < 0) {
    workDir.rewind();
    readItem(-1);
    nrItems = nextItem;
  }
  return nrItems;
}

//
// Return from procedure or close out the Print Job.
//
void CardReader::fileHasFinished() {
  myfile.close();

  #if HAS_MEDIA_SUBCALLS
    if (file_subcall_ctr > 0) { // Resume calling file after closing procedure
      file_subcall_ctr--;
      openFileRead(proc_filenames[file_subcall_ctr], 2); // 2 = Returning from sub-procedure
      setIndex(filespos[file_subcall_ctr]);
      startOrResumeFilePrinting();
      return;
    }
  #endif

  endFilePrintNow(TERN_(SD_RESORT, true));

  flag.sdprintdone = true;          // Stop getting bytes from the SD card
  marlin.setState(MF_SD_COMPLETE);  // Tell Marlin to enqueue M1001 soon

  TERN_(CREALITY_RTS, RTS_SDFileCompleted());
}

#if ENABLED(AUTO_REPORT_SD_STATUS)
  AutoReporter<CardReader::AutoReportSD> CardReader::auto_reporter;
#endif

#if ENABLED(POWER_LOSS_RECOVERY)

  bool CardReader::jobRecoverFileExists() {
    const bool exists = isMounted() && recovery.file.open(&root, recovery.filename, O_READ);
    if (exists) recovery.file.close();
    return exists;
  }

  void CardReader::openJobRecoveryFile(const bool read) {
    if (!isMounted()) return;
    if (recovery.file.isOpen()) return;
    if (!recovery.file.open(&root, recovery.filename, read ? O_READ : O_CREAT | O_WRITE | O_TRUNC | O_SYNC))
      openFailed(recovery.filename);
    else if (!read)
      echo_write_to_file(recovery.filename);
  }

  // Removing the job recovery file currently requires closing
  // the file being printed, so during SD printing the file should
  // be zeroed and written instead of deleted.
  void CardReader::removeJobRecoveryFile() {
    if (jobRecoverFileExists()) {
      recovery.init();
      removeFile(recovery.filename);
      TERN_(SOVOL_SV06_RTS, poweroff_continue = false);
      #if ENABLED(DEBUG_POWER_LOSS_RECOVERY)
        SERIAL_ECHOLN(F("Power-loss file delete"), jobRecoverFileExists() ? F(" failed.") : F("d."));
      #endif
    }
  }

#endif // POWER_LOSS_RECOVERY

#endif // HAS_MEDIA
