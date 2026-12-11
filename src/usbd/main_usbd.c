/* USBD 版主程序：CDC 虚拟串口 + HID，走 PA11/PA12 上的 USBD 控制器
 *   基址 0x40023400
 *   时钟 = RCC_APB1PCENR bit23
 *   分频 = CFGR0[23:22] = 00 (PLL/1) → USB 48MHz
 */

#include "usb_lib.h"
#include "usb_conf.h"
#include "hw_config.h"
#include "wch_uart.h"

void clock_init_48m(void);
void hid_keepalive(void);
void uart_init(uint32_t baud, int fmt);
void uart_putc(uint8_t c);
int  uart_getc(uint8_t *c);
int  cdc_get_byte(uint8_t *b);
int  cdc_tx_busy(void);
void cdc_send(const uint8_t *buf, uint16_t len);
extern volatile uint32_t g_clock_hse;
extern volatile uint32_t g_istr_count, g_istr_last, g_istr_reset, g_istr_ctr;
extern volatile uint32_t g_cdc_out_bytes, g_cdc_out_pkts;
extern volatile uint32_t g_hid_pkts, g_hid_cmds, g_hid_last_len;

#define DBG(i)  (*(volatile uint32_t *)(0x20001FD0u + 4u * (i)))
#define HB(i)   (*(volatile uint32_t *)(0x20001FF0u + 4u * (i)))

/* 只把 PA0/PA1/PA4/PA6 配置成推挽输出并保持关闭，不打开任何端口。
 * 命令（PORT n ON）只改输出锁存器，所以引脚必须先配成输出才有驱动能力。 */
static void port_gpio_init(void)
{
    uint32_t cfg;
    *(volatile uint32_t *)0x40021018u |= (1u << 2);        /* RCC_APB2PCENR: IOPAEN */
    cfg  = *(volatile uint32_t *)0x40010800u;              /* GPIOA_CFGLR */
    cfg &= ~((0xFu << 0) | (0xFu << 4) | (0xFu << 16) | (0xFu << 24)); /* PA0 PA1 PA4 PA6 */
    cfg |=  ((0x3u << 0) | (0x3u << 4) | (0x3u << 16) | (0x3u << 24)); /* 推挽输出 50MHz */
    *(volatile uint32_t *)0x40010800u = cfg;
    *(volatile uint32_t *)0x4001080Cu &= ~((1u << 0) | (1u << 1) | (1u << 4) | (1u << 6));
}

static void port_power_on(void)
{
    uint32_t cfg, i;

    *(volatile uint32_t *)0x40021018u |= (1u << 2);        /* RCC_APB2PCENR: IOPAEN */
    cfg  = *(volatile uint32_t *)0x40010800u;
    cfg &= ~(0xFu | (0xFu << 4) | (0xFu << 16));
    cfg |=   0x3u | (0x3u << 4) | (0x3u << 16);            /* PA0/PA1/PA4 输出 */
    *(volatile uint32_t *)0x40010800u = cfg;
    *(volatile uint32_t *)0x4001080Cu |= (1u << 0);
    for (i = 0; i < 900000u; i++) { }        /* 约 300ms */
    *(volatile uint32_t *)0x4001080Cu |= (1u << 1);
    for (i = 0; i < 900000u; i++) { }
    *(volatile uint32_t *)0x4001080Cu |= (1u << 4);
    for (i = 0; i < 900000u; i++) { }
}

int main(void)
{
    volatile uint32_t loop = 0, ka = 0;

    DBG(0) = 0xA0;
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
    Delay_Init();
    DBG(0) = 0xA1;

    clock_init_48m();
    DBG(0) = 0xA2;

    /* 端口默认关闭：三个 10uF 同时充电的涌流会干扰 USB。
     * 改为收到 "PORT n ON" 命令再逐路打开。 */
    port_gpio_init();
    DBG(0) = 0xA3;

    /* TIM2_Init(); 隔离实验：去掉定时器 */
    uart_init(115200u, 0);   /* 纯轮询串口，无 DMA/中断 */
    DBG(0) = 0xA4;

    Set_USBConfig();
    DBG(0) = 0xA5;

    USB_Init();
    DBG(0) = 0xA6;

    USB_Interrupts_Config();

    /* ---- 默认状态：三路 USB 端口全部打开 ----
     * 策略：USB 先建立并稳定，再推迟 3 秒开始逐路供电，
     * 每路之间间隔 2.5 秒，让 VBUS 有充分时间恢复，
     * 避免涌流把已经建立的 USB 链路冲断。 */
    Delay_Ms(3000);                                   /* 等 USB 枚举完全稳定 */
    *(volatile uint32_t *)0x4001080Cu |= (1u << 0);   /* 端口 1 */
    DBG(5) = 1;
    Delay_Ms(2500);
    *(volatile uint32_t *)0x4001080Cu |= (1u << 1);   /* 端口 2 */
    DBG(5) = 2;
    Delay_Ms(2500);
    *(volatile uint32_t *)0x4001080Cu |= (1u << 4);   /* 端口 3 */
    DBG(5) = 3;
    Delay_Ms(500);
    DBG(0) = 0xA7;


    for (;;) {
        loop++;
        HB(0) = loop;
        /* CDC -> 串口 */
        { uint8_t b; while (cdc_get_byte(&b)) uart_putc(b); }
        /* 串口 -> CDC */
        if (!cdc_tx_busy()) {
            uint8_t tmp[64]; uint16_t n = 0;
            while (n < 64u && uart_getc(&tmp[n])) n++;
            if (n) cdc_send(tmp, n);
        }

        DBG(1) = g_istr_count;
        DBG(2) = g_istr_last;
        DBG(3) = g_istr_reset;
        DBG(4) = g_istr_ctr;
        DBG(5) = _GetDADDR();
        DBG(6) = g_hid_pkts;
        DBG(7) = g_hid_cmds;
        /* 不在这里延时：串口 115200 每 87us 一个字节，延时会导致 RX 溢出 */
        /* 保活改由主机侧轮询触发，固件不再主动发空报告 */
    }
}
