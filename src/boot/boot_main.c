/* ============================================================================
 * Bootloader —— CH32V203F6P6
 *
 * 设计要点：
 *   - 初始化序列与应用固件**完全一致**（已实测该序列 USB 枚举稳定）
 *   - 上电先把所有电源开关关掉（PA0/PA1/PA4 端口、PA6 外部电源）
 *   - 开 2 秒烧写窗口，期间可通过 HID 发命令烧写应用区
 *   - 窗口内收到命令 → 保持 bootloader；收到 RUN 或跳转条件满足 → 跳应用
 *   - 只占 0x0000~0x37FF，应用从 0x3800 开始
 * ==========================================================================*/

#include "usb_lib.h"
#include "usb_conf.h"
#include "hw_config.h"

void clock_init_48m(void);
void uart_init(uint32_t baud, int fmt);
void uart_putc(uint8_t c);

extern volatile uint32_t g_boot_active;   /* 1 = 收到过命令 */
extern volatile uint32_t g_boot_run;      /* 1 = 请求跳转应用 */

#define DBG(i)  (*(volatile uint32_t *)(0x20001000u + 4u * (i)))

#define APP_BASE        0x00003800u
#define APP_END         0x00008000u
#define BOOT_WINDOW_MS  2000u

/* ---------------- 电源全部关闭 ----------------
 * 与应用里的 port_gpio_init() 完全相同：把 PA0/PA1/PA4/PA6 配成推挽输出并输出低。 */
static void power_all_off(void)
{
    uint32_t cfg;

    *(volatile uint32_t *)0x40021018u |= (1u << 2);        /* RCC_APB2PCENR: IOPAEN */
    cfg  = *(volatile uint32_t *)0x40010800u;              /* GPIOA_CFGLR */
    cfg &= ~((0xFu << 0) | (0xFu << 4) | (0xFu << 16) | (0xFu << 24));
    cfg |=  ((0x3u << 0) | (0x3u << 4) | (0x3u << 16) | (0x3u << 24));
    *(volatile uint32_t *)0x40010800u = cfg;
    *(volatile uint32_t *)0x4001080Cu &= ~((1u << 0) | (1u << 1) | (1u << 4) | (1u << 6));
}

/* ---------------- 跳到应用 ----------------
 * 应用区的第一个字是它的复位入口（WCH 向量表第 0 项 = _start），
 * 应用自己的启动代码会设置 sp / gp / mtvec，所以这里只需要关中断后跳过去。 */
/* 判断应用区是否有合法镜像：
 * 应用镜像的第一个字是启动文件的 `.init`，即一条 `j handle_reset`（JAL x0），
 * 所以检查 opcode 是不是 0x6F，并确认跳转目标落在应用区内。
 * 擦除后的 flash 实测可能是 0xE339E339 这类残留值，必须能识别出来。 */
static int app_valid(void)
{
    uint32_t w = *(volatile uint32_t *)APP_BASE;
    int32_t  imm;
    uint32_t target;

    if ((w & 0x7Fu) != 0x6Fu) return 0;          /* 不是 JAL 指令 */

    imm = (int32_t)((((w >> 31) & 1u) << 20) |
                    (((w >> 21) & 0x3FFu) << 1) |
                    (((w >> 20) & 1u) << 11) |
                    (((w >> 12) & 0xFFu) << 12));
    if (imm & 0x100000) imm -= 0x200000;         /* 符号扩展 */

    target = APP_BASE + (uint32_t)imm;
    return (target >= APP_BASE && target < APP_END);
}

/* 跳到应用：应用入口就是 APP_BASE 本身（第一条指令），
 * 应用自己的启动代码会设置 sp / gp / mtvec。 */
static void jump_to_app(void)
{
    if (!app_valid()) {
        return;                                   /* 没有有效应用，留在 bootloader */
    }

    /* 先关 USB 上拉，让主机看到断开；应用初始化 USB 后会重新枚举 */
    USB_Port_Set(DISABLE, DISABLE);
    Delay_Ms(200);

    __disable_irq();
    NVIC->IRER[0] = 0xFFFFFFFFu;

    ((void (*)(void))APP_BASE)();
}
int main(void)
{
    uint32_t elapsed = 0;

    /* ---- 与应用固件完全相同的初始化顺序 ---- */
    DBG(0) = 0xB0;
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
    Delay_Init();
    DBG(0) = 0xB1;

    clock_init_48m();
    DBG(0) = 0xB2;

    power_all_off();
    DBG(0) = 0xB3;

    uart_init(115200u, 0);
    DBG(0) = 0xB4;

    Set_USBConfig();
    DBG(0) = 0xB5;

    USB_Init();
    DBG(0) = 0xB6;

    USB_Interrupts_Config();
    DBG(0) = 0xB7;

    /* ---- 2 秒烧写窗口 ---- */
    while (elapsed < BOOT_WINDOW_MS) {
        Delay_Ms(1);
        elapsed++;
        DBG(1) = elapsed;
        if (g_boot_active) break;            /* 收到命令，留在 bootloader */
    }

    if (!g_boot_active) {
        jump_to_app();
    }

    /* ---- 服务模式：等命令，收到 RUN 就跳应用 ---- */
    {
        uint32_t tick = 0;
        for (;;) {
            Delay_Ms(1);
            DBG(2)++;

            /* 定期清掉 CNTR 里的 PDWN / LP_MODE / FSUSP，
             * 防止主机短暂空闲把设备挂起后再也回不来。
             * 必须用 32 位访问（16 位写会触发异常）。 */
            if (++tick >= 100u) {
                tick = 0;
                *(volatile uint32_t *)0x40005C40u &= ~0x0Eu;
            }

            if (g_boot_run) jump_to_app();
        }
    }
}
