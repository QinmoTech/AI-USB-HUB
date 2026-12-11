/* ============================================================================
 * uart.c —— USART2 驱动（纯寄存器）
 *
 *   PA2 = USART2_TX（复用推挽输出）
 *   PA3 = USART2_RX（上拉输入）
 *   APB1 时钟 48MHz（由 clock_init_48m 建立）
 * ==========================================================================*/

#include "uart.h"

#define REG32(a)        (*(volatile uint32_t *)(a))

/* ------------------------------ USART2 ----------------------------------- */
#define USART2_BASE     0x40004400u
#define USART2_STATR    REG32(USART2_BASE + 0x00u)
#define USART2_DATAR    REG32(USART2_BASE + 0x04u)
#define USART2_BRR      REG32(USART2_BASE + 0x08u)
#define USART2_CTLR1    REG32(USART2_BASE + 0x0Cu)
#define USART2_CTLR2    REG32(USART2_BASE + 0x10u)
#define USART2_CTLR3    REG32(USART2_BASE + 0x14u)

#define USART_STATR_TXE   (1u << 7)
#define USART_STATR_TC    (1u << 6)
#define USART_STATR_RXNE  (1u << 5)

#define USART_CTLR1_UE    (1u << 13)
#define USART_CTLR1_M     (1u << 12)   /* 0=8 位, 1=9 位 */
#define USART_CTLR1_PCE   (1u << 10)
#define USART_CTLR1_PS    (1u << 9)    /* 0=偶校验, 1=奇校验 */
#define USART_CTLR1_TE    (1u << 3)
#define USART_CTLR1_RE    (1u << 2)

/* ------------------------------- RCC ------------------------------------- */
#define RCC_APB1PCENR   REG32(0x4002101Cu)
#define RCC_USART2EN    (1u << 17)
#define RCC_IOPAEN      (1u << 2)
#define RCC_APB2PCENR   REG32(0x40021018u)

/* ------------------------------- GPIO ------------------------------------ */
#define GPIOA_BASE      0x40010800u
#define GPIOA_CFGLR     REG32(GPIOA_BASE + 0x00u)
#define GPIOA_OUTDR     REG32(GPIOA_BASE + 0x0Cu)

extern volatile uint32_t SystemCoreClock;

static uint32_t s_baud = 115200u;
static uart_fmt_t s_fmt = UART_8N1;

/* 按当前 SystemCoreClock 计算 BRR：BRR = PCLK / baud（定点，含 4 位小数） */
static void uart_apply_baud(void)
{
    uint32_t div = (SystemCoreClock + s_baud / 2u) / s_baud;
    USART2_BRR = div;
}

static void uart_apply_fmt(void)
{
    uint32_t c1 = USART_CTLR1_UE | USART_CTLR1_TE | USART_CTLR1_RE;
    uint32_t c2 = USART2_CTLR2;

    c2 &= ~(3u << 12);                 /* 停止位 */

    switch (s_fmt) {
    case UART_8N1:
        break;
    case UART_8N2:
        c2 |= (2u << 12);              /* 2 个停止位 */
        break;
    case UART_8E1:
        c1 |= USART_CTLR1_PCE;         /* 偶校验 */
        break;
    case UART_8O1:
        c1 |= USART_CTLR1_PCE | USART_CTLR1_PS;
        break;
    }
    USART2_CTLR1 = c1;
    USART2_CTLR2 = c2;
}

void uart_init(uint32_t baud, uart_fmt_t fmt)
{
    uint32_t cfg;

    s_baud = baud;
    s_fmt  = fmt;

    /* 时钟 */
    RCC_APB2PCENR |= RCC_IOPAEN;
    (void)RCC_APB2PCENR;
    RCC_APB1PCENR |= RCC_USART2EN;
    (void)RCC_APB1PCENR;

    /* PA2 = 复用推挽 50MHz (0xB)，PA3 = 上拉输入 (0x8，且 OUTDR 置 1) */
    cfg  = GPIOA_CFGLR;
    cfg &= ~((0xFu << 8) | (0xFu << 12));
    cfg |=  ((0xBu << 8) | (0x8u << 12));
    GPIOA_CFGLR = cfg;
    GPIOA_OUTDR |= (1u << 3);          /* PA3 选上拉 */

    uart_apply_baud();
    uart_apply_fmt();
}

void uart_set_baud(uint32_t baud)
{
    if (baud < 300u) baud = 300u;
    s_baud = baud;
    uart_apply_baud();
}

void uart_set_fmt(uart_fmt_t fmt)
{
    if (fmt > UART_8O1) return;
    s_fmt = fmt;
    uart_apply_fmt();
}

uint32_t uart_get_baud(void)   { return s_baud; }
uart_fmt_t uart_get_fmt(void)  { return s_fmt; }

const char *uart_fmt_str(void)
{
    switch (s_fmt) {
    case UART_8N2: return "8N2";
    case UART_8E1: return "8E1";
    case UART_8O1: return "8O1";
    default:       return "8N1";
    }
}

int uart_rx_ready(void)
{
    return (USART2_STATR & USART_STATR_RXNE) ? 1 : 0;
}

int uart_getc(uint8_t *c)
{
    if (!(USART2_STATR & USART_STATR_RXNE)) return 0;
    *c = (uint8_t)(USART2_DATAR & 0xFFu);
    return 1;
}

void uart_putc(uint8_t c)
{
    while (!(USART2_STATR & USART_STATR_TXE)) { }
    USART2_DATAR = c;
}

void uart_write(const uint8_t *p, uint32_t n)
{
    while (n--) uart_putc(*p++);
}

void uart_poll(void)
{
    /* 预留：将来可在此把接收数据搬进环形缓冲区 */
}

/* 自环自检：J6 上把 PA2(TX) 和 PA3(RX) 短接即可验证整条串口链路 */
int uart_selftest(void)
{
    static const uint8_t pat[] = "CH32V203-UART";
    uint32_t i;
    const uint32_t n = (uint32_t)(sizeof(pat) - 1u);

    /* 先清掉可能残留的接收数据 */
    while (uart_rx_ready()) { uint8_t d; uart_getc(&d); }

    for (i = 0; i < n; i++) uart_putc(pat[i]);

    for (i = 0; i < n; i++) {
        uint32_t guard = 60000u;
        uint8_t  c;
        while (!uart_rx_ready() && guard--) { }
        if (!uart_rx_ready()) return 0;
        uart_getc(&c);
        if (c != pat[i]) return 0;
    }
    return 1;
}
