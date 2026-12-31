/**********************************
 * serialize access to FatFS between core0 (drive timers)
 * and core1 (GUI / file browser)
 *
 * FatFS is built with FF_FS_REENTRANT = 0, so concurrent API calls
 * from the two cores must be serialized by the application.
 ***********************************/

#include "ff.h"
#include "pico/mutex.h"
#include "pico/stdlib.h"

static recursive_mutex_t fatfs_mutex;
static bool fatfs_mutex_ready = false;

void fs_lock_init(void)
{
    if (!fatfs_mutex_ready)
    {
        recursive_mutex_init(&fatfs_mutex);
        fatfs_mutex_ready = true;
    }
}

void fs_lock_acquire(void)
{
    fs_lock_init();
    recursive_mutex_enter_blocking(&fatfs_mutex);
}

void fs_lock_release(void)
{
    recursive_mutex_exit(&fatfs_mutex);
}

FRESULT fs_f_mount(FATFS* fs, const TCHAR* path, BYTE opt)
{
    fs_lock_acquire();
    FRESULT fr = f_mount(fs, path, opt);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_unmount(const TCHAR* path)
{
    fs_lock_acquire();
    FRESULT fr = f_unmount(path);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_opendir(DIR* dp, const TCHAR* path)
{
    fs_lock_acquire();
    FRESULT fr = f_opendir(dp, path);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_closedir(DIR* dp)
{
    fs_lock_acquire();
    FRESULT fr = f_closedir(dp);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_readdir(DIR* dp, FILINFO* fno)
{
    fs_lock_acquire();
    FRESULT fr = f_readdir(dp, fno);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_chdir(const TCHAR* path)
{
    fs_lock_acquire();
    FRESULT fr = f_chdir(path);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_open(FIL* fp, const TCHAR* path, BYTE mode)
{
    fs_lock_acquire();
    FRESULT fr = f_open(fp, path, mode);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_close(FIL* fp)
{
    fs_lock_acquire();
    FRESULT fr = f_close(fp);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_read(FIL* fp, void* buff, UINT btr, UINT* br)
{
    fs_lock_acquire();
    FRESULT fr = f_read(fp, buff, btr, br);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_write(FIL* fp, const void* buff, UINT btw, UINT* bw)
{
    fs_lock_acquire();
    FRESULT fr = f_write(fp, buff, btw, bw);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_lseek(FIL* fp, FSIZE_t ofs)
{
    fs_lock_acquire();
    FRESULT fr = f_lseek(fp, ofs);
    fs_lock_release();
    return fr;
}

FRESULT fs_f_sync(FIL* fp)
{
    fs_lock_acquire();
    FRESULT fr = f_sync(fp);
    fs_lock_release();
    return fr;
}
