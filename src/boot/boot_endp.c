/* ============================================================================
 * Bootloader 的 HID 端点处理 —— 固件烧写协议
 *
 * 主机通过 HID 输出报告（64 字节）发文本命令，bootloader 用输入报告回复。
 * 命令：
 *   INFO                      -> "BOOT 1.0 APP=3800"
 *   ERASE <addr> <len>        -> "OK"      按 1KB 页擦除
 *   W <addr> <hex bytes>      -> "OK"      写入（地址需 2 字节对齐）
 *   CRC <addr> <len>          -> "CRC <hex>"  简单累加校验
 *   STAY                      -> "OK"      保持 bootloader
 *   RUN                       -> "OK"      跳转应用
 * ==========================================================================*/

#include "usb_lib.h"
#include "usb_conf.h"
#include "usb_pwr.h"
#include "usb_prop.h"

#include <string.h>

extern uint8_t HID_Buffer[];
extern uint8_t USBD_Endp3_Busy;

volatile uint32_t g_boot_active = 0;
volatile uint32_t g_boot_run    = 0;
volatile uint32_t g_boot_busy   = 0;
volatile uint32_t g_boot_bytes  = 0;

#define FLASH_BASE_ADDR   0x08000000u
#define APP_BASE          0x00003800u
#define APP_END           0x00008000u
#define PAGE_SIZE         1024u

/* ---- 极简 flash 操作（直接寄存器，不依赖库，省空间）---- */
#define FLASH_KEYR   (*(volatile uint32_t *)0x40022004u)
#define FLASH_STATR  (*(volatile uint32_t *)0x4002200Cu)
#define FLASH_CTLR   (*(volatile uint32_t *)0x40022010u)
#define FLASH_ADDR   (*(volatile uint32_t *)0x40022014u)

/* 只检查真正的错误位：bit2 = PGERR（编程错误），bit4 = WRPRTERR（写保护）
 * 注意 bit5 = EOP（操作完成），是成功标志，绝不能当成错误。 */
static int flash_wait(void)
{
    uint32_t guard = 2000000u;
    while ((FLASH_STATR & 0x01u) && guard--) { }     /* BSY */
    return (FLASH_STATR & 0x14u) ? 0 : 1;
}

static void flash_unlock(void)
{
    FLASH_KEYR = 0x45670123u;
    FLASH_KEYR = 0xCDEF89ABu;
}

static int flash_erase_page(uint32_t phys)
{
    if (!flash_wait()) return 0;
    FLASH_CTLR |= 0x02u;                 /* PER */
    FLASH_ADDR = phys;
    FLASH_CTLR |= 0x40u;                 /* STRT */
    if (!flash_wait()) { FLASH_CTLR &= ~0x02u; return 0; }
    FLASH_CTLR &= ~0x02u;
    return 1;
}

static int flash_program_half(uint32_t phys, uint16_t data)
{
    if (!flash_wait()) return 0;
    FLASH_CTLR |= 0x01u;                 /* PG */
    *(volatile uint16_t *)phys = data;
    if (!flash_wait()) { FLASH_CTLR &= ~0x01u; return 0; }
    FLASH_CTLR &= ~0x01u;
    return 1;
}

/* ---------------- 工具函数 ---------------- */
static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static uint32_t parse_hex(const char **pp)
{
    uint32_t v = 0;
    int d;
    while ((d = hex_val(**pp)) >= 0) { v = (v << 4) | (uint32_t)d; (*pp)++; }
    return v;
}

static int hexlen(const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (hex_val(s[2 * i]) < 0 || hex_val(s[2 * i + 1]) < 0) break;
    }
    return i;
}

/* ---------------- 回复 ---------------- */
static void reply(const char *s)
{
    uint16_t n = 0;
    while (s[n] && n < 63) { HID_Buffer[n] = (uint8_t)s[n]; n++; }
    while (n < 64) { HID_Buffer[n++] = 0; }
    USB_SIL_Write(ENDP4, HID_Buffer, 64);
    SetEPTxValid(ENDP4);
}

static char resp[80];

/* ---------------- 命令处理 ---------------- */
static void boot_exec(char *line)
{
    const char *p = line;

    g_boot_active = 1;

    if (!strncmp(p, "INFO", 4)) {
        uint32_t e = *(volatile uint32_t *)APP_BASE;
        if (e == 0xFFFFFFFFu || e == 0u) reply("BOOT 1.0 APP=EMPTY");
        else reply("BOOT 1.0 APP=3800");
        return;
    }

    if (!strncmp(p, "STAY", 4)) { reply("OK STAY"); return; }

    if (!strncmp(p, "RUN", 3)) { reply("OK RUN"); g_boot_run = 1; return; }

    if (!strncmp(p, "ERASE ", 6)) {
        uint32_t a, l, end;
        p += 6;
        a = parse_hex(&p);
        while (*p == ' ') p++;
        l = parse_hex(&p);

        if (a < APP_BASE || a >= APP_END) { reply("ERR RANGE"); return; }
        end = a + l;
        if (end > APP_END || l == 0) { reply("ERR RANGE"); return; }

        g_boot_busy = 1;
        flash_unlock();
        for (a = a & ~(PAGE_SIZE - 1u); a < end; a += PAGE_SIZE) {
            if (!flash_erase_page(FLASH_BASE_ADDR + a)) {
                g_boot_busy = 0;
                reply("ERR ERASE");
                return;
            }
        }
        g_boot_busy = 0;
        reply("OK");
        return;
    }

    if (!strncmp(p, "W ", 2)) {
        uint32_t a, i, n;
        const char *h;
        p += 2;
        a = parse_hex(&p);
        while (*p == ' ') p++;
        h = p;
        n = (uint32_t)hexlen(h, 28);            /* 最多 28 字节 */

        if (a < APP_BASE || a + n > APP_END) { reply("ERR RANGE"); return; }
        if (a & 1u) { reply("ERR ALIGN"); return; }
        if (n == 0) { reply("ERR LEN"); return; }

        g_boot_busy = 1;
        flash_unlock();

        /* flash 只能按 16 位半字编程，必须把相邻两个字节合成一个半字。
         * 偶数地址起、成对写入；末尾若是单字节，高字节补 0xFF。 */
        for (i = 0; i < n; i += 2) {
            uint16_t lo = (uint16_t)((hex_val(h[2 * i]) << 4) | hex_val(h[2 * i + 1]));
            uint16_t hi = 0xFFu;
            uint32_t phys;

            if (i + 1 < n) {
                hi = (uint16_t)((hex_val(h[2 * (i + 1)]) << 4) | hex_val(h[2 * (i + 1) + 1]));
            }
            phys = FLASH_BASE_ADDR + a + i;
            if (!flash_program_half(phys, (uint16_t)(lo | (hi << 8)))) {
                g_boot_busy = 0;
                reply("ERR PROG");
                return;
            }
        }
        g_boot_busy = 0;
        g_boot_bytes += n;
        reply("OK");
        return;
    }
    if (!strncmp(p, "CRC ", 4)) {
        uint32_t a, l, i, sum = 0;
        p += 4;
        a = parse_hex(&p);
        while (*p == ' ') p++;
        l = parse_hex(&p);
        if (a < APP_BASE || a + l > APP_END) { reply("ERR RANGE"); return; }
        for (i = 0; i < l; i++) sum += *(volatile uint8_t *)(FLASH_BASE_ADDR + a + i);
        {
            static const char hx[] = "0123456789ABCDEF";
            char out[16];
            int k;
            out[0] = 'C'; out[1] = 'R'; out[2] = 'C'; out[3] = ' ';
            for (k = 0; k < 8; k++) out[4 + k] = hx[(sum >> (28 - 4 * k)) & 0xF];
            out[12] = 0;
            reply(out);
        }
        return;
    }

    reply("ERR CMD");
}

/* ---------------- HID 端点 ---------------- */

void EP1_IN_Callback(void) { }

void EP2_OUT_Callback(void)
{
    SetEPRxValid(ENDP2);
}

void EP3_IN_Callback(void)
{
    USBD_Endp3_Busy = 0;
}

void EP4_IN_Callback(void) { }

void EP4_OUT_Callback(void)
{
    uint16_t cnt, start = 0;

    cnt = USB_SIL_Read(ENDP4, HID_Buffer);
    if (cnt > 64) cnt = 64;

    while (cnt > 0 && (HID_Buffer[cnt - 1] == 0x00 ||
                       HID_Buffer[cnt - 1] == '\r' ||
                       HID_Buffer[cnt - 1] == '\n')) cnt--;

    if (cnt > 0 && HID_Buffer[0] == 0x00) start = 1;

    if (cnt > start) {
        HID_Buffer[cnt] = 0;
        strncpy(resp, (char *)&HID_Buffer[start], sizeof(resp) - 1);
        resp[sizeof(resp) - 1] = 0;
        boot_exec(resp);
    }

    SetEPRxValid(ENDP4);
}
