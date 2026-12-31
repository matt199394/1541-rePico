/**********************************
 * header - global variables & defines
 *
 * Author: F00K42
 * Last change: 2026/02/14
 ***********************************/

#ifndef _GLOBALS_H_
#define _GLOBALS_H_

#include <stdio.h>
#include <stdint.h>
#include "pico/stdlib.h"


/////
#define LCD_LINE_COUNT  (LCD_ROWS)
#define LCD_LINE_SIZE   (LCD_COLS)

// Spur auf dem der Lesekopf beim Start/Reset stehen soll
// Track 17 --> Directory (Tracks 0..41 !)
#define DIRECTORY_TRACK (17)
#define INIT_TRACK      DIRECTORY_TRACK
#define MENU_DATA_TRACK (16)
#define SELECTOR_TRACK  (18)

#define PRGFILE_TRACK   (16)  // we have Tracks 0..16 to store a PRG file into
#define SCRATCH_TRACK   (18)  // we use Tracks 18..41 for preparing the PRG data

#define NUM_TRACKS_MAX  (42)
#define NUM_TRACKS_MIN  (35)
#define NUM_TRACKS_STD  NUM_TRACKS_MAX    // used to be (35)... but we can handle 42 tracks always.
#define NUM_SPEEDZONES  (4)

#define GCR_SYNCMARK    (0xFF)
// *** definition of GCR-structure
// see: https://ist.uwaterloo.ca/~schepers/formats/G64.TXT

#define G64_VERSION     (0x00)
#define G64_TRACKCOUNT  NUM_TRACKS_MAX
#define G64_TRACKSIZE   (7928)  // = 0x1ef8

extern const uint16_t d64_track_offset[NUM_TRACKS_MAX];
extern const uint8_t d64_sector_count[NUM_SPEEDZONES];
extern uint8_t d64_track_zone[NUM_TRACKS_MAX];
extern const uint8_t default_d64_track_zone[NUM_TRACKS_MAX];

#define D64_SECTOR_SIZE (256)

extern const uint8_t g64_head[12];
extern uint32_t g64_jumptable[2*G64_TRACKCOUNT];
extern uint32_t g64_speedtable[2*G64_TRACKCOUNT];

#define G64_HEADERSIZE (sizeof(g64_head)+sizeof(g64_jumptable)+sizeof(g64_speedtable)) // should be 684 bytes

extern const uint8_t g64_speedzones[NUM_SPEEDZONES];

extern uint16_t g64_tracklen[G64_TRACKCOUNT];

// Total number of 256 byte sectors of a 42 track D64 image (802 sectors).
#define D64_TOTAL_SECTORS_MAX   (802)
#define D64_IMAGE_BUFFER_SIZE   (D64_TOTAL_SECTORS_MAX * D64_SECTOR_SIZE) // 205312 bytes

// Extra guard bytes after a G64 track: the GCR decoder/encoder relies on a
// little scratch space past the logical track end for wrapped bytes.
#define GCR_TRACK_BUFFER_SIZE   (G64_TRACKSIZE + 512)

// Raw 42-track D64 image buffer. Used for:
//  - D64 images read from SD card (whole image kept in RAM)
//  - generated virtual images (selector/menu/TXT/PRG)
// This replaces the former full GCR image (g64_tracks[42][7928]) which
// did not fit into RP2040 SRAM.
extern uint8_t d64_image_buffer[D64_IMAGE_BUFFER_SIZE];

// Active GCR track played/recorded in real time by the byte timer ISR.
extern uint8_t gcr_track_active[GCR_TRACK_BUFFER_SIZE];

// Work buffer for GUI/save/metadata operations (G64 read, D64 conversion).
extern uint8_t gcr_track_work[GCR_TRACK_BUFFER_SIZE];

// Set by the byte timer ISR when the active GCR track was modified.
extern volatile bool disk_active_dirty;

extern uint8_t id1;    // id1 and id2 identify a floppy-disk
extern uint8_t id2;    // - these need to change to .. signal a disk-change or after a format...

enum {UNDEF_IMAGE, G64_IMAGE, D64_IMAGE, PRG_IMAGE, TXT_IMAGE, SELECTOR_IMAGE};

extern const int64_t bytetimer_values[NUM_SPEEDZONES];

extern const uint8_t d64_sector_gap[NUM_SPEEDZONES];

#define HEADER_GAP_BYTES (9)

// Zeit die nach der letzten Stepperaktivität vergehen muss, um einen neuen Track von SD Karte zu laden
// (1541 Original Rom schaltet STP1 alle 15ms)
// Default 15
#define STEPPER_DELAY_TIME (5)

extern bool block_data_changes;

extern const char* version_str;
#endif
