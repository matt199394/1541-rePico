/**********************************
 * header - serialize access to FatFS between core0 (drive timers)
 * and core1 (GUI / file browser)
 ***********************************/

#ifndef _FS_LOCK_H_
#define _FS_LOCK_H_

#include "ff.h"

void fs_lock_init(void);

void fs_lock_acquire(void);
void fs_lock_release(void);

FRESULT fs_f_mount(FATFS* fs, const TCHAR* path, BYTE opt);
FRESULT fs_f_unmount(const TCHAR* path);
FRESULT fs_f_opendir(DIR* dp, const TCHAR* path);
FRESULT fs_f_closedir(DIR* dp);
FRESULT fs_f_readdir(DIR* dp, FILINFO* fno);
FRESULT fs_f_chdir(const TCHAR* path);
FRESULT fs_f_open(FIL* fp, const TCHAR* path, BYTE mode);
FRESULT fs_f_close(FIL* fp);
FRESULT fs_f_read(FIL* fp, void* buff, UINT btr, UINT* br);
FRESULT fs_f_write(FIL* fp, const void* buff, UINT btw, UINT* bw);
FRESULT fs_f_lseek(FIL* fp, FSIZE_t ofs);
FRESULT fs_f_sync(FIL* fp);

/* Transparently replace the FatFS API in the project sources with locked wrappers. */
#ifdef f_unmount
#undef f_unmount
#endif
#define f_mount     fs_f_mount
#define f_unmount   fs_f_unmount
#define f_opendir   fs_f_opendir
#define f_closedir  fs_f_closedir
#define f_readdir   fs_f_readdir
#define f_chdir     fs_f_chdir
#define f_open      fs_f_open
#define f_close     fs_f_close
#define f_read      fs_f_read
#define f_write     fs_f_write
#define f_lseek     fs_f_lseek
#define f_sync      fs_f_sync

#endif // _FS_LOCK_H_
