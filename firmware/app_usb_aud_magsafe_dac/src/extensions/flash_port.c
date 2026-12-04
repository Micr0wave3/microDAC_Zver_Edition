// MagSafe hi-fi DAC, firmware 2.5: the W25Q32JW flash data partition, shared with lib_dfu.
//
// The settings store (settings_store.c) and USB firmware updates (lib_dfu, in lib_xua's endpoint 0
// thread) both use the flash on tile 0. lib_dfu opens the flash through two weak functions,
// flash_enable_ports() and flash_disable_ports(); this file replaces them with versions that
// take a lock, so a settings write and a firmware update can never run into each other. lib_dfu
// waits for the lock (a settings write takes at most a sector erase, ~400 ms worst case); the
// settings store only tries, and comes back later if an update holds the flash.
//
// The data partition is what xflash leaves after the boot partition:
//     xflash --boot-partition-size 0x200000 --factory app_usb_aud_magsafe_dac.xe
// gives 2 MB for the factory and upgrade images and 2 MB of data.
#include <stdint.h>
#include <string.h>
#include "board.h"
#include "settings_store.h"

#if defined(__xcore__)

#include <platform.h>
#include <quadflashlib.h>
#include "xua_conf.h"
#include "swlock.h"
#include "dfu_flash.h"

static fl_QSPIPorts s_ports = {PORT_SQI_CS, PORT_SQI_SCLK, PORT_SQI_SIO, XS1_CLKBLK_3};
static fl_QuadDeviceSpec s_spec[] = {DFU_USER_FLASH_DEVICE};
static swlock_t s_flash_lock = SWLOCK_INITIAL_VALUE;
static int s_connected = 0;

static int connect(void)
{
    if (s_connected)
        return 0;
    if (fl_connectToDevice(&s_ports, s_spec, sizeof(s_spec) / sizeof(fl_QuadDeviceSpec)) != 0)
        return -1;
    s_connected = 1;
    return 0;
}

static void disconnect(void)
{
    if (s_connected)
        fl_disconnect();
    s_connected = 0;
}

/* lib_dfu: replaces the weak versions in dfu_flashlib_user.c */
enum flash_status flash_enable_ports()
{
    swlock_acquire(&s_flash_lock);
    if (connect() != 0)
    {
        swlock_release(&s_flash_lock);
        return DFU_FLASH_OPEN_ERROR;
    }
    return DFU_FLASH_OK;
}

enum flash_status flash_disable_ports()
{
    disconnect();
    swlock_release(&s_flash_lock);
    return DFU_FLASH_OK;
}

/* ---- settings store side */
int fp_open(void)
{
    if (swlock_try_acquire(&s_flash_lock) == SWLOCK_NOT_ACQUIRED)
        return -1;                              /* a firmware update has the flash */
    if (connect() != 0)
    {
        swlock_release(&s_flash_lock);
        return -2;
    }
    return 0;
}

void fp_close(void)
{
    disconnect();
    swlock_release(&s_flash_lock);
}

unsigned fp_num_sectors(void)
{
    return fl_getNumDataSectors();
}

unsigned fp_pages_per_sector(unsigned s)
{
    unsigned ps = fl_getPageSize();
    return ps ? fl_getDataSectorSize(s) / ps : 0;
}

int fp_read_page(unsigned page, uint8_t buf[STORE_PAGE_BYTES])
{
    return fl_readDataPage(page, buf);
}

int fp_write_page(unsigned page, const uint8_t buf[STORE_PAGE_BYTES])
{
    return fl_writeDataPage(page, buf);
}

int fp_erase_sector(unsigned s)
{
    return fl_eraseDataSector(s);
}

#else /* host build: a RAM flash for the tests in firmware/test */

#define SIM_SECTORS     (96)        /* the settings rings and the IR slots (ir_store.h) */
#define SIM_PAGES       (16)
uint8_t g_sim_flash[SIM_SECTORS * SIM_PAGES][STORE_PAGE_BYTES];
int g_sim_flash_inited = 0;
int g_sim_fail_writes = 0;          /* tests: make the next N page writes fail */

static void sim_init(void)
{
    if (!g_sim_flash_inited)
    {
        memset(g_sim_flash, 0xFF, sizeof g_sim_flash);
        g_sim_flash_inited = 1;
    }
}

int fp_open(void) { sim_init(); return 0; }
void fp_close(void) {}
unsigned fp_num_sectors(void) { return SIM_SECTORS; }
unsigned fp_pages_per_sector(unsigned s) { (void) s; return SIM_PAGES; }

int fp_read_page(unsigned page, uint8_t buf[STORE_PAGE_BYTES])
{
    sim_init();
    if (page >= SIM_SECTORS * SIM_PAGES) return -1;
    memcpy(buf, g_sim_flash[page], STORE_PAGE_BYTES);
    return 0;
}

int fp_write_page(unsigned page, const uint8_t buf[STORE_PAGE_BYTES])
{
    sim_init();
    if (page >= SIM_SECTORS * SIM_PAGES) return -1;
    if (g_sim_fail_writes > 0)
    {
        g_sim_fail_writes--;
        for (int i = 0; i < STORE_PAGE_BYTES; i += 7)       /* a torn write */
            g_sim_flash[page][i] &= buf[i];
        return 0;
    }
    for (int i = 0; i < STORE_PAGE_BYTES; i++)
        g_sim_flash[page][i] &= buf[i];                     /* NOR: bits only go 1 -> 0 */
    return 0;
}

int fp_erase_sector(unsigned s)
{
    sim_init();
    if (s >= SIM_SECTORS) return -1;
    memset(g_sim_flash[s * SIM_PAGES], 0xFF, SIM_PAGES * STORE_PAGE_BYTES);
    return 0;
}

#endif
