/**********************************
 * read and write image routines
 *
 * Author: F00K42
 * Last change: 2026/06/21
 *
 * Ported to RP2040:
 *  - D64 images and generated virtual images (menu/selector/TXT/PRG) are
 *    stored as raw D64 data in d64_image_buffer (205312 bytes for 42 tracks).
 *  - G64 images are streamed track-by-track from SD card into a single
 *    active GCR track buffer (gcr_track_active).
 ***********************************/

#include "rw_routines.h"
#include "menu_image.h"
#include "globals.h"
#include "gcr.h"
#include "fs_lock.h"

#include <string.h>

extern volatile bool image_dirty;

enum {
    DISK_BACKEND_NONE = 0,
    DISK_BACKEND_D64_RAM,
    DISK_BACKEND_G64_SD
};

static uint8_t  disk_backend = DISK_BACKEND_NONE;
static bool     disk_is_virtual = false;
static uint8_t  disk_active_track = 0xFF;
static uint32_t disk_image_size = 0;
static char     disk_image_path[512];
static FIL      disk_fd;
static bool     disk_fd_open = false;
static bool     disk_fd_write = false;

/* ------------------------------------------------------------------------- */
/* disk backend helpers                                                      */
/* ------------------------------------------------------------------------- */

void disk_set_image_path(const char* dir, const char* filename)
{
    size_t len = strlen(dir);
    if ((len > 0) && (dir[len-1] == '/'))
    {
        snprintf(disk_image_path, sizeof(disk_image_path), "%s%s", dir, filename);
    }
    else
    {
        snprintf(disk_image_path, sizeof(disk_image_path), "%s/%s", dir, filename);
    }
}

static void disk_close_fd(void)
{
    if (disk_fd_open)
    {
        (void) f_close(&disk_fd);
        disk_fd_open = false;
        disk_fd_write = false;
    }
}

void disk_open_virtual_image(void)
{
    disk_close_fd();
    disk_backend = DISK_BACKEND_D64_RAM;
    disk_is_virtual = true;
    disk_image_size = D64_IMAGE_BUFFER_SIZE;
    disk_image_path[0] = 0;
    disk_active_track = 0xFF;
    disk_active_dirty = false;
}

void disk_close_image(void)
{
    if (disk_backend != DISK_BACKEND_NONE)
    {
        if (disk_active_dirty)
        {
            (void) disk_active_flush();
        }
        if ((disk_backend == DISK_BACKEND_D64_RAM) && !disk_is_virtual && image_dirty)
        {
            (void) disk_writeback_file();
        }
        if ((disk_backend == DISK_BACKEND_G64_SD) && disk_fd_open && image_dirty)
        {
            (void) f_sync(&disk_fd);
        }
    }

    disk_close_fd();
    disk_backend = DISK_BACKEND_NONE;
    disk_is_virtual = false;
    disk_image_size = 0;
    disk_image_path[0] = 0;
    disk_active_track = 0xFF;
    disk_active_dirty = false;
    image_dirty = false;
}

bool disk_image_file_active(void)
{
    if (DISK_BACKEND_G64_SD == disk_backend)
    {
        return true;
    }
    return (DISK_BACKEND_D64_RAM == disk_backend) && !disk_is_virtual;
}

static bool disk_g64_ensure_write(void)
{
    if (disk_fd_open && disk_fd_write)
    {
        return true;
    }

    fs_lock_acquire();
    if (disk_fd_open)
    {
        (void) f_close(&disk_fd);
        disk_fd_open = false;
    }

    FRESULT fr = f_open(&disk_fd, disk_image_path, FA_READ | FA_WRITE);
    if (FR_OK == fr)
    {
        disk_fd_open = true;
        disk_fd_write = true;
        fs_lock_release();
        return true;
    }

    /* fallback: keep playback working if the file/card is read-only */
    fr = f_open(&disk_fd, disk_image_path, FA_READ);
    if (FR_OK == fr)
    {
        disk_fd_open = true;
        disk_fd_write = false;
    }
    fs_lock_release();
    return false;
}

static bool disk_g64_read_track(uint8_t track_nr, uint8_t* dest, uint16_t* out_len)
{
    uint32_t offset = g64_jumptable[track_nr << 1];

    if (0 == offset)
    {
        memset(dest, 0x00, G64_TRACKSIZE);
        memset(&dest[G64_TRACKSIZE], 0x55, GCR_TRACK_BUFFER_SIZE - G64_TRACKSIZE);
        *out_len = G64_TRACKSIZE;
        return true;
    }

    if (!disk_fd_open)
    {
        return false;
    }

    uint16_t len = g64_tracklen[track_nr];
    if (len > G64_TRACKSIZE)
    {
        len = G64_TRACKSIZE;
    }

    fs_lock_acquire();
    FRESULT fr = f_lseek(&disk_fd, (FSIZE_t) offset + (FSIZE_t) sizeof(uint16_t));
    UINT bytes_read = 0;
    if (FR_OK == fr)
    {
        fr = f_read(&disk_fd, dest, len, &bytes_read);
    }
    fs_lock_release();

    if ((FR_OK != fr) || (len != bytes_read))
    {
        return false;
    }

    if (len < G64_TRACKSIZE)
    {
        memset(&dest[len], 0x55, G64_TRACKSIZE - len);
    }
    if (G64_TRACKSIZE < GCR_TRACK_BUFFER_SIZE)
    {
        memset(&dest[G64_TRACKSIZE], 0x55, GCR_TRACK_BUFFER_SIZE - G64_TRACKSIZE);
    }
    *out_len = len ? len : G64_TRACKSIZE;
    return true;
}

static bool disk_write_d64_file(void)
{
    if (disk_is_virtual || (disk_backend != DISK_BACKEND_D64_RAM))
    {
        return true;
    }
    if (0 == disk_image_path[0])
    {
        return true;
    }

    if (disk_active_dirty)
    {
        if (!disk_active_flush())
        {
            return false;
        }
    }

    disk_close_fd();

    FRESULT fr = f_open(&disk_fd, disk_image_path, FA_CREATE_ALWAYS | FA_WRITE);
    if (FR_OK != fr)
    {
        return false;
    }
    disk_fd_open = true;
    disk_fd_write = true;

    uint32_t size = disk_image_size;
    if ((0 == size) || (size > D64_IMAGE_BUFFER_SIZE))
    {
        size = D64_IMAGE_BUFFER_SIZE;
    }

    fs_lock_acquire();
    UINT bytes_write = 0;
    fr = f_write(&disk_fd, d64_image_buffer, size, &bytes_write);
    FRESULT fr_close = f_close(&disk_fd);
    fs_lock_release();
    disk_fd_open = false;
    disk_fd_write = false;

    return ((FR_OK == fr) && (FR_OK == fr_close) && (bytes_write == size));
}

bool disk_writeback_file(void)
{
    if (DISK_BACKEND_NONE == disk_backend)
    {
        return true;
    }

    bool prev_block = block_data_changes;
    block_data_changes = true;

    bool ok = true;
    if (disk_active_dirty)
    {
        ok = disk_active_flush();
    }

    if (ok)
    {
        if (DISK_BACKEND_G64_SD == disk_backend)
        {
            if (disk_fd_open)
            {
                ok = (FR_OK == f_sync(&disk_fd));
            }
        }
        else if (DISK_BACKEND_D64_RAM == disk_backend)
        {
            if (!disk_is_virtual)
            {
                ok = disk_write_d64_file();
            }
        }
    }

    block_data_changes = prev_block;
    return ok;
}

/* ------------------------------------------------------------------------- */
/* GCR <-> D64 conversion                                                    */
/* ------------------------------------------------------------------------- */

uint16_t d64_track_to_gcr(uint8_t track_nr, uint8_t image_id1, uint8_t image_id2, uint8_t* gcr_out)
{
    uint8_t* P;
    uint8_t buffer[4];
    uint8_t header_bytes[5];
    uint8_t sector_data[257];
    const uint8_t* track_base;

    const uint8_t num_of_sectors = d64_sector_count[d64_track_zone[track_nr]];
    const uint8_t chksum_trackid = (track_nr+1) ^ image_id2 ^ image_id1;
    const uint8_t gap_size = d64_sector_gap[d64_track_zone[track_nr]];

    buffer[0] = image_id2;
    buffer[1] = image_id1;
    buffer[2] = 0x0F;
    buffer[3] = 0x0F;
    ConvertToGCR(buffer, header_bytes);

    track_base = &d64_image_buffer[((uint32_t) d64_track_offset[track_nr]) << 8];
    P = gcr_out;

    for (uint8_t sector_nr=0; sector_nr < num_of_sectors; ++sector_nr)
    {
        sector_data[0] = 0x07;      // data-marker for all sectors
        memcpy(&sector_data[1], &track_base[sector_nr * D64_SECTOR_SIZE], D64_SECTOR_SIZE);

        P[0] = GCR_SYNCMARK;        // SYNC
        P[1] = GCR_SYNCMARK;
        P[2] = GCR_SYNCMARK;
        P[3] = GCR_SYNCMARK;
        P[4] = GCR_SYNCMARK;

        buffer[0] = 0x08;                           // Header Markierung
        buffer[1] = sector_nr ^ chksum_trackid;     // Checksumme
        buffer[2] = sector_nr;
        buffer[3] = track_nr+1;
        ConvertToGCR(buffer, &P[5]);

        P[10] = header_bytes[0];
        P[11] = header_bytes[1];
        P[12] = header_bytes[2];
        P[13] = header_bytes[3];
        P[14] = header_bytes[4];
        P += 15;

        // GAP Bytes als Lücke
        for (uint8_t i = HEADER_GAP_BYTES; i>0; --i)
        {
            *P++ = 0x55;
        }

        // SYNC
        *P++ = GCR_SYNCMARK;
        *P++ = GCR_SYNCMARK;
        *P++ = GCR_SYNCMARK;
        *P++ = GCR_SYNCMARK;
        *P++ = GCR_SYNCMARK;

        uint8_t SUM = 0x07;     // checksum is prefilled with data-marker
        for (int i=0; i<257; ++i)
        {
            SUM ^= sector_data[i];
        }

        for (int i=0; i<256; i+=4)
        {
            ConvertToGCR(&(sector_data[i]), P);
            P += 5;
        }

        buffer[0] = sector_data[256];
        buffer[1] = SUM;   // Checksum
        buffer[2] = 0;
        buffer[3] = 0;
        ConvertToGCR(buffer, P);
        P += 5;

        // GCR Bytes als Lücken auffüllen
        memset(P, 0x55, gap_size);
        P += gap_size;
    }

    uint16_t track_len = (uint16_t) (P - gcr_out);
    g64_tracklen[track_nr] = track_len;

    if (track_len < G64_TRACKSIZE)
    {
        memset(P, 0x55, G64_TRACKSIZE - track_len);
    }
    return track_len;
}

bool gcr_track_to_d64(uint8_t track_nr, uint8_t* gcr, uint16_t gcr_len)
{
    uint8_t* P = gcr;
    uint8_t* P_end = gcr + gcr_len;
    const uint8_t sector_nr = d64_sector_count[d64_track_zone[track_nr]];
    const uint32_t offset_track = ((uint32_t) d64_track_offset[track_nr]) << 8;
    uint8_t decoded[260];
    uint8_t header[4];

    if (0 == gcr_len)
    {
        return false;
    }

    // find first track-marker .. FF FF 52 ... FF FF 55
    do
    {
        // tricky thing.. while searching for first track-marker
        // copy all "wrapped" bytes of last sector to the end again.
        uint8_t temp;
        while ((temp = *P++) != GCR_SYNCMARK)
        {
            if (P >= P_end)
            {
                return false;
            }
            *P_end++ = temp;
        }
        if (*P++ == GCR_SYNCMARK)
        {
            while (*P == GCR_SYNCMARK)
            {
                ++P;
            }
            if (*P == 0x52)
            {
                break;
            }
        }
        if (P >= P_end)
        {
            return false;
        }
    } while (1);

    ConvertFromGCR(P, header);
    if ((track_nr+1) != header[3])
    {
        return false;
    }
    uint8_t sector = header[2];
    if (sector >= sector_nr)
    {
        sector %= sector_nr;
    }
    P += 5; // skip the header
    P += 5; // skip the header-gap-bytes

    // find sector-marker
    do
    {
        while (*P++ != GCR_SYNCMARK)
        {
            if (P >= P_end)
            {
                return false;
            }
        }
        if (*P++ == GCR_SYNCMARK)
        {
            while (*P == GCR_SYNCMARK)
            {
                ++P;
            }
            if (*P == 0x55)
            {
                break;
            }
        }
        if (P >= P_end)
        {
            return false;
        }
    } while (1);

    uint8_t* Out_P = decoded;
    for (int i=0; i<65; ++i)
    {
        ConvertFromGCR(P, Out_P);
        P += 5;
        Out_P += 4;
    }
    memcpy(&d64_image_buffer[offset_track + (uint32_t)sector * D64_SECTOR_SIZE], &decoded[1], D64_SECTOR_SIZE);

    for (uint8_t num=0; num<(sector_nr-1); ++num)
    {
        // find track-marker .. FF FF 52 ... FF FF 55
        do
        {
            while (*P++ != GCR_SYNCMARK)
            {
                if (P >= P_end)
                {
                    return true;    // keep already decoded sectors
                }
            }
            if (*P++ == GCR_SYNCMARK)
            {
                while (*P == GCR_SYNCMARK)
                {
                    ++P;
                }
                if (*P == 0x52)
                {
                    break;
                }
            }
            if (P >= P_end)
            {
                return true;
            }
        } while (1);

        ConvertFromGCR(P, header);
        if ((track_nr+1) != header[3])
        {
            return false;
        }
        P += 4;
        sector = header[2];
        if (sector >= sector_nr)
        {
            sector %= sector_nr;
        }

        // find sector-marker
        do
        {
            while (*P++ != GCR_SYNCMARK)
            {
                if (P >= P_end)
                {
                    return true;
                }
            }
            if (*P++ == GCR_SYNCMARK)
            {
                while (*P == GCR_SYNCMARK)
                {
                    ++P;
                }
                if (*P == 0x55)
                {
                    break;
                }
            }
            if (P >= P_end)
            {
                return true;
            }
        } while (1);

        Out_P = decoded;
        for (int i=0; i<65; ++i)
        {
            ConvertFromGCR(P, Out_P);
            P += 5;
            Out_P += 4;
        }
        memcpy(&d64_image_buffer[offset_track + (uint32_t)sector * D64_SECTOR_SIZE], &decoded[1], D64_SECTOR_SIZE);
    }

    return true;
}

/* ------------------------------------------------------------------------- */
/* track cache backend                                                       */
/* ------------------------------------------------------------------------- */

bool disk_active_flush(void)
{
    if (!disk_active_dirty)
    {
        return true;
    }
    if ((0xFF == disk_active_track) || (DISK_BACKEND_NONE == disk_backend))
    {
        disk_active_dirty = false;
        return true;
    }

    bool prev_block = block_data_changes;
    block_data_changes = true;

    bool ok = true;
    if (DISK_BACKEND_D64_RAM == disk_backend)
    {
        ok = gcr_track_to_d64(disk_active_track, gcr_track_active, g64_tracklen[disk_active_track]);
    }
    else if (DISK_BACKEND_G64_SD == disk_backend)
    {
        uint32_t offset = g64_jumptable[disk_active_track << 1];
        if (0 != offset)
        {
            if (!disk_g64_ensure_write())
            {
                ok = false;
            }
            else
            {
                uint16_t len = g64_tracklen[disk_active_track];
                if (len > G64_TRACKSIZE)
                {
                    len = G64_TRACKSIZE;
                }
                fs_lock_acquire();
                FRESULT fr = f_lseek(&disk_fd, (FSIZE_t) offset + (FSIZE_t) sizeof(uint16_t));
                UINT bytes_write = 0;
                if (FR_OK == fr)
                {
                    fr = f_write(&disk_fd, gcr_track_active, len, &bytes_write);
                }
                if (FR_OK == fr)
                {
                    (void) f_sync(&disk_fd);
                }
                fs_lock_release();
                if ((FR_OK != fr) || (bytes_write != len))
                {
                    ok = false;
                }
            }
        }
    }

    block_data_changes = prev_block;
    if (ok)
    {
        disk_active_dirty = false;
    }
    return ok;
}

bool disk_track_load(uint8_t track_nr)
{
    if ((DISK_BACKEND_NONE == disk_backend) || (track_nr >= NUM_TRACKS_MAX))
    {
        return false;
    }

    if (disk_active_track == track_nr)
    {
        // same physical track (half-track step): keep active buffer
        return true;
    }

    if ((0xFF != disk_active_track) && disk_active_dirty)
    {
        (void) disk_active_flush();
    }

    bool ok = false;
    if (DISK_BACKEND_D64_RAM == disk_backend)
    {
        (void) d64_track_to_gcr(track_nr, id1, id2, gcr_track_active);
        ok = true;
    }
    else if (DISK_BACKEND_G64_SD == disk_backend)
    {
        uint16_t len = 0;
        ok = disk_g64_read_track(track_nr, gcr_track_active, &len);
        if (ok)
        {
            g64_tracklen[track_nr] = len;
        }
    }

    if (!ok)
    {
        memset(gcr_track_active, 0x00, G64_TRACKSIZE);
        g64_tracklen[track_nr] = G64_TRACKSIZE;
    }

    disk_active_track = track_nr;
    disk_active_dirty = false;
    return ok;
}

/* ------------------------------------------------------------------------- */
/* image mount (read from SD)                                                */
/* ------------------------------------------------------------------------- */

static int8_t read_d64_image(FIL* fd, FILINFO fileinfo)
{
    FSIZE_t fsize = fileinfo.fsize;
    if (fsize > D64_IMAGE_BUFFER_SIZE)
    {
        fsize = D64_IMAGE_BUFFER_SIZE;
    }

    memset(d64_image_buffer, 0, sizeof(d64_image_buffer));
    memset(g64_jumptable, 0, sizeof(g64_jumptable));
    memset(g64_speedtable, 0, sizeof(g64_speedtable));
    memset(g64_tracklen, 0, sizeof(g64_tracklen));
    memcpy(d64_track_zone, default_d64_track_zone, sizeof(default_d64_track_zone));

    if (FR_OK != f_lseek(fd, 0))
    {
        return -1;
    }
    UINT bytes_read = 0;
    if ((0 < fsize) && ((FR_OK != f_read(fd, d64_image_buffer, (UINT) fsize, &bytes_read)) || (bytes_read != fsize)))
    {
        return -1;
    }

    id1 = 0xFF;
    id2 = 0xFF;
    uint32_t dir_offset = (((uint32_t) d64_track_offset[DIRECTORY_TRACK]) << 8) + DIR_ID_OFFSET;
    if ((dir_offset + 1) < (uint32_t) fsize)
    {
        id1 = d64_image_buffer[dir_offset];
        id2 = d64_image_buffer[dir_offset + 1];
    }

    disk_close_fd();
    disk_backend = DISK_BACKEND_D64_RAM;
    disk_is_virtual = false;
    disk_image_size = (uint32_t) fsize;
    disk_active_track = 0xFF;
    disk_active_dirty = false;
    return 1;
}

static int8_t read_g64_image(FIL* fd, FILINFO fileinfo)
{
    (void) fileinfo;

    id1 = 0xFF;
    id2 = 0xFF;

    uint8_t header[sizeof(g64_head)];
    UINT bytes_read = 0;
    if ((FR_OK != f_lseek(fd, 0)) ||
        (FR_OK != f_read(fd, header, sizeof(g64_head), &bytes_read)) ||
        (sizeof(g64_head) != bytes_read) ||
        (0 != memcmp(header, g64_head, 8)))
    {
        return -1;
    }

    bytes_read = 0;
    if ((FR_OK != f_read(fd, g64_jumptable, sizeof(g64_jumptable), &bytes_read)) ||
        (sizeof(g64_jumptable) != bytes_read))
    {
        return -1;
    }
    bytes_read = 0;
    if ((FR_OK != f_read(fd, g64_speedtable, sizeof(g64_speedtable), &bytes_read)) ||
        (sizeof(g64_speedtable) != bytes_read))
    {
        return -1;
    }

    int8_t last_track = -1;
    memset(g64_tracklen, 0, sizeof(g64_tracklen));

    for (uint8_t track_nr=0; track_nr<G64_TRACKCOUNT; track_nr++)
    {
        uint32_t speed_set = g64_speedtable[track_nr<<1];
        if (4 > speed_set)
        {
            d64_track_zone[track_nr] = (uint8_t) 3 - (uint8_t) (speed_set & 0x0F);
        }
        else
        {
            // speed zone defined (see G64.TXT)
            // TODO: implement byte-wise speed-setting
            d64_track_zone[track_nr] = 3;
        }

        uint32_t offset = g64_jumptable[track_nr<<1];
        if (0 == offset)
        {
            g64_tracklen[track_nr] = 0;
            continue;
        }

        if (FR_OK != f_lseek(fd, offset))
        {
            return -1;
        }
        bytes_read = 0;
        if ((FR_OK != f_read(fd, &g64_tracklen[track_nr], sizeof(g64_tracklen[0]), &bytes_read)) ||
            (sizeof(g64_tracklen[0]) != bytes_read))
        {
            return -1;
        }
        last_track = (int8_t) track_nr;
    }

    disk_close_fd();
    if (FR_OK != f_open(&disk_fd, disk_image_path, FA_READ))
    {
        return -1;
    }
    disk_fd_open = true;
    disk_fd_write = false;

    if (0 < last_track)
    {
        uint16_t len = 0;
        if (disk_g64_read_track((uint8_t) last_track, gcr_track_work, &len))
        {
            uint8_t* P = gcr_track_work;
            const uint8_t* P_end = &gcr_track_work[len];
            uint8_t decoded[4];

            // find first track-marker .. FF FF 52 ... FF FF 55
            do
            {
                while ((GCR_SYNCMARK != *P++) && (P < P_end)) { }
                if (P >= P_end)
                {
                    id1 = 0x7F; id2 = 0x7F; break;
                }
                if (GCR_SYNCMARK == *P++)
                {
                    while (GCR_SYNCMARK == *P) { ++P; }
                    if (0x52 == *P)
                    {
                        break;
                    }
                }
            } while (1);

            if (0x7F != id1)
            {
                P += 5; // skip the header
                ConvertFromGCR(P, decoded);
                id2 = decoded[0];
                id1 = decoded[1];
            }
        }
    }

    disk_backend = DISK_BACKEND_G64_SD;
    disk_is_virtual = false;
    disk_image_size = 0;
    disk_active_track = 0xFF;
    disk_active_dirty = false;
    return 1;
}

static int8_t read_prg_image(FIL* fd, FILINFO fileinfo)
{
    const uint8_t id_buffer[]={" 1541"};
    id1 = id_buffer[0];
    id2 = id_buffer[1];
    const uint8_t num_max_tracks = NUM_TRACKS_STD;

    generate_empty_image(id1, id2, num_max_tracks);

    size_t file_size = fileinfo.fsize;
    uint32_t dir_offset = ((uint32_t) d64_track_offset[DIRECTORY_TRACK]) << 8;
    uint32_t front_capacity = ((uint32_t) d64_track_offset[DIRECTORY_TRACK]) - ((uint32_t) d64_track_offset[0]);
    front_capacity *= 254u;    // 2 link bytes per sector
    uint32_t tail_capacity = D64_IMAGE_BUFFER_SIZE - dir_offset;

    if ((file_size > front_capacity) || (file_size > tail_capacity))
    {
        return -1;
    }

    uint8_t* file_buffer_pointer = &d64_image_buffer[dir_offset];
    if (FR_OK != f_lseek(fd, 0))
    {
        return -1;
    }
    UINT bytes_read = 0;
    if ((FR_OK != f_read(fd, file_buffer_pointer, (UINT) file_size, &bytes_read)) ||
        (bytes_read != file_size))
    {
        return -1;
    }

    (void) fill_tracks_with_file(PRGFILE_TRACK, file_buffer_pointer, file_size, FILL_UP, num_max_tracks, id1, id2);

    // clean out temporary data from directory track and remaining tail
    memset(&d64_image_buffer[dir_offset], 0, D64_IMAGE_BUFFER_SIZE - dir_offset);

    generate_bam("PRG-LOADER", id_buffer);
    char FILENAME[16]={0xA0};
    size_t namelen = strlen(fileinfo.fname);
    if (namelen > 4)
    {
        namelen -= 4;  // remove ".prg"
    }
    else
    {
        namelen = 0;
    }
    if (namelen > 16)
    {
        namelen = 16;
    }
    memcpy(FILENAME, fileinfo.fname, namelen);
    generate_directory_entry(FILENAME, CBMDOS_TYPE_PRG, PRGFILE_TRACK, 0, ((uint16_t) (fileinfo.fsize/254))+1);

    disk_close_fd();
    disk_backend = DISK_BACKEND_D64_RAM;
    disk_is_virtual = true;
    disk_image_size = D64_IMAGE_BUFFER_SIZE;
    disk_active_track = 0xFF;
    disk_active_dirty = false;
    return 1;
}

int8_t read_disk(FIL* fd, const int image_type, FILINFO fileinfo)
{
    switch (image_type)
    {
        case G64_IMAGE:
            return read_g64_image(fd, fileinfo);
        case D64_IMAGE:
            return read_d64_image(fd, fileinfo);
        case PRG_IMAGE:
            return read_prg_image(fd, fileinfo);
        default:
            break;
    }
    return -1;
}

/* ------------------------------------------------------------------------- */
/* image saving (G64 / D64 export)                                           */
/* ------------------------------------------------------------------------- */

static bool g64_get_track_for_save(uint8_t track_nr, uint8_t* dest, uint16_t* out_len)
{
    if (DISK_BACKEND_G64_SD == disk_backend)
    {
        if (0 == g64_jumptable[track_nr << 1])
        {
            memset(dest, 0x00, G64_TRACKSIZE);
            *out_len = G64_TRACKSIZE;
            return true;
        }
        uint16_t len = 0;
        if (!disk_g64_read_track(track_nr, dest, &len))
        {
            return false;
        }
        *out_len = (len > G64_TRACKSIZE) ? G64_TRACKSIZE : len;
        if (0 == *out_len)
        {
            *out_len = G64_TRACKSIZE;
        }
        return true;
    }
    else if (DISK_BACKEND_D64_RAM == disk_backend)
    {
        uint16_t len = d64_track_to_gcr(track_nr, id1, id2, dest);
        *out_len = len;
        return true;
    }
    return false;
}

static bool write_u32(FIL* fd, uint32_t value)
{
    UINT bytes_write = 0;
    return (FR_OK == f_write(fd, &value, sizeof(value), &bytes_write)) && (sizeof(value) == bytes_write);
}

int8_t write_disk(FIL* fd, const int image_type, const uint8_t num_tracks)
{
    if ((DISK_BACKEND_NONE == disk_backend) || (num_tracks > NUM_TRACKS_MAX))
    {
        return -1;
    }

    bool prev_block = block_data_changes;
    block_data_changes = true;

    int8_t result = -1;

    if (G64_IMAGE == image_type)
    {
        UINT bytes_write = 0;

        if ((FR_OK != f_write(fd, g64_head, sizeof(g64_head), &bytes_write)) ||
            (sizeof(g64_head) != bytes_write))
        {
            result = -1;
        }
        else
        {
            bool ok = true;
            // jumptable (2 entries per track, odd entry unused)
            for (uint8_t track_nr=0; ok && (track_nr<G64_TRACKCOUNT); ++track_nr)
            {
                uint32_t offset = (uint32_t) G64_HEADERSIZE +
                                  (uint32_t) track_nr * (G64_TRACKSIZE + sizeof(uint16_t));
                ok = write_u32(fd, offset) && write_u32(fd, 0);
            }
            // speedtable
            for (uint8_t track_nr=0; ok && (track_nr<G64_TRACKCOUNT); ++track_nr)
            {
                uint32_t speed_even = (DISK_BACKEND_G64_SD == disk_backend)
                                        ? g64_speedtable[track_nr<<1]
                                        : (uint32_t) g64_speedzones[d64_track_zone[track_nr]];
                uint32_t speed_odd  = (DISK_BACKEND_G64_SD == disk_backend)
                                        ? g64_speedtable[(track_nr<<1)+1]
                                        : 0;
                ok = write_u32(fd, speed_even) && write_u32(fd, speed_odd);
            }

            result = 0;
            for (uint8_t track_nr=0; ok && (track_nr<num_tracks); ++track_nr)
            {
                uint16_t len = 0;
                if (!g64_get_track_for_save(track_nr, gcr_track_work, &len))
                {
                    ok = false;
                    result = -(int8_t)track_nr - 1;
                    break;
                }
                if ((FR_OK != f_write(fd, &len, sizeof(len), &bytes_write)) ||
                    (sizeof(len) != bytes_write))
                {
                    ok = false;
                    result = -(int8_t)track_nr - 20;
                    break;
                }
                if ((FR_OK != f_write(fd, gcr_track_work, G64_TRACKSIZE, &bytes_write)) ||
                    (G64_TRACKSIZE != bytes_write))
                {
                    ok = false;
                    result = -(int8_t)track_nr - 40;
                    break;
                }
                result = (int8_t) track_nr + 1;
            }
        }
    }
    else if (D64_IMAGE == image_type)
    {
        bool ok = true;

        if (disk_active_dirty)
        {
            ok = disk_active_flush();
        }

        if (ok && (DISK_BACKEND_G64_SD == disk_backend))
        {
            // G64 source: decrypt all tracks into the (unused) raw D64 buffer
            memset(d64_image_buffer, 0, sizeof(d64_image_buffer));
            for (uint8_t track_nr=0; ok && (track_nr<num_tracks); ++track_nr)
            {
                if (0 == g64_jumptable[track_nr << 1])
                {
                    continue;
                }
                uint16_t len = 0;
                if (!disk_g64_read_track(track_nr, gcr_track_work, &len))
                {
                    ok = false;
                    break;
                }
                ok = gcr_track_to_d64(track_nr, gcr_track_work, len);
            }
        }

        if (ok)
        {
            uint32_t size = D64_IMAGE_BUFFER_SIZE;
            if ((DISK_BACKEND_D64_RAM == disk_backend) && !disk_is_virtual && (disk_image_size > 0))
            {
                size = disk_image_size;
                if (size > D64_IMAGE_BUFFER_SIZE)
                {
                    size = D64_IMAGE_BUFFER_SIZE;
                }
            }
            UINT bytes_write = 0;
            ok = (FR_OK == f_write(fd, d64_image_buffer, size, &bytes_write)) &&
                 (bytes_write == size);
            result = ok ? (int8_t)(num_tracks - 1) : -1;
        }
    }

    block_data_changes = prev_block;
    return result;
}

/* ------------------------------------------------------------------------- */
/* D64 raw track helpers used by virtual image generation                    */
/* ------------------------------------------------------------------------- */

size_t buffer_to_track(uint8_t* buffer, const size_t buffer_len, const uint8_t track_nr, uint8_t next_sector, uint8_t* last_sector)
{
    size_t      remaining_size = buffer_len;
    uint8_t*    Dest_P;
    uint8_t*    Buffer_P = buffer;
    uint8_t     current_sector;
    const uint8_t sector_interleave = (d64_track_zone[track_nr] == 2) ? 11 : 10;
    const uint8_t num_of_sectors = d64_sector_count[d64_track_zone[track_nr]];
    uint8_t*    track_base = &d64_image_buffer[((uint32_t) d64_track_offset[track_nr]) << 8];

    memset(track_base, 0, (size_t) num_of_sectors * D64_SECTOR_SIZE);

    do
    {
        current_sector = next_sector;
        Dest_P = &track_base[(uint32_t) current_sector * D64_SECTOR_SIZE];
        size_t copy_size = D64_SECTOR_SIZE - 2;
        if (remaining_size < copy_size)
        {
            copy_size = remaining_size;
        }
        memcpy(&Dest_P[2], Buffer_P, copy_size);

        remaining_size -= copy_size;
        if (0 == remaining_size)
        {
            Dest_P[0] = 0x00;
            Dest_P[1] = (uint8_t) (copy_size + 1);
            break;
        }
        Buffer_P += copy_size;

        next_sector = (current_sector + sector_interleave) % num_of_sectors;
        Dest_P[0] = track_nr + 1;
        Dest_P[1] = next_sector;
    } while (0 != next_sector);

    *last_sector = current_sector;

    return remaining_size;
}

int8_t fill_tracks_with_file(int8_t file_track, uint8_t* file_buffer_pointer, size_t buffer_size, const fill_direction_t direction, const uint8_t num_max_tracks, const uint8_t my_id1, const uint8_t my_id2)
{
    (void) my_id1;
    (void) my_id2;

    size_t buffer_left;
    uint8_t prev_sector = 0;
    int8_t next_file_track = file_track;
    do
    {
        buffer_left = buffer_to_track(file_buffer_pointer, buffer_size, file_track, 0, &prev_sector);
        if (0 < buffer_left)
        {
            next_file_track = file_track - 1 + direction;
            file_buffer_pointer += (buffer_size - buffer_left);
            buffer_size = buffer_left;
            // last sector ?? -> update last sector-chain-pointer to new "file_track,0"...
            uint8_t* track_base = &d64_image_buffer[((uint32_t) d64_track_offset[file_track]) << 8];
            uint8_t* last_sector_p = &track_base[(uint32_t) prev_sector * D64_SECTOR_SIZE];
            last_sector_p[0] = (uint8_t) (next_file_track + 1);
            last_sector_p[1] = 0;
        }
        file_track = next_file_track;
    } while ((0 < buffer_left) && (0 <= file_track) && (num_max_tracks > file_track));

    return file_track;
}
