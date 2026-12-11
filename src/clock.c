/* ============================================================================
 * clock.c —— CH32V203 时钟：目标 48MHz
 *
 * 波特率扫描实测发现：原来写 "HSI 8MHz ×6 = 48MHz" 是错的。
 *   PLLSRC = 0 选的是 **HSI/2 = 4MHz**，4×6 = 24MHz，
 *   于是串口配 115200 实际只有 57600（差一倍）。
 *
 * 现在的策略（两条路都到 48MHz）：
 *   优先 HSE 12MHz（板上 Y2）÷1 ×4 = 48MHz  —— 晶振精度高，串口最稳
 *   起振超时则回退 HSI/2 4MHz ×12 = 48MHz   —— 不依赖外部器件
 * ==========================================================================*/

#include <stdint.h>

#define REG32(a)        (*(volatile uint32_t *)(a))

/* ------------------------------- RCC ------------------------------------- */
#define RCC_CTLR        REG32(0x40021000u)
#define RCC_CFGR0       REG32(0x40021004u)

#define RCC_HSION       (1u << 0)
#define RCC_HSIRDY      (1u << 1)
#define RCC_HSEON       (1u << 16)
#define RCC_HSERDY      (1u << 17)
#define RCC_PLLON       (1u << 24)
#define RCC_PLLRDY      (1u << 25)

#define RCC_SW_MASK     (3u << 0)
#define RCC_SW_PLL      (2u << 0)
#define RCC_SWS_MASK    (3u << 2)
#define RCC_SWS_PLL     (2u << 2)

#define RCC_PLLSRC      (1u << 16)      /* 0 = HSI/2, 1 = HSE */
#define RCC_PLLXTPRE    (1u << 17)      /* 1 = HSE/2 */
#define RCC_PLLMULL_POS 18
#define RCC_USBPRE_MASK (3u << 22)      /* bit23:22 编码: 00=PLL/1 01=PLL/2 10=PLL/3 11=PLL/5 */
#define RCC_PPRE1_POS   8
#define RCC_PPRE2_POS   11

/* PLLMULL 编码：值 = 倍频数 - 2 */
#define PLLMULL_X4      2u              /* 12MHz ×4 = 48MHz */
#define PLLMULL_X12     10u             /* 4MHz  ×12 = 48MHz */

/* ------------------------------ FLASH ------------------------------------ */
#define FLASH_ACTLR     REG32(0x40022000u)

volatile uint32_t SystemCoreClock = 8000000u;
/* 1 = 用 HSE(12MHz 晶振)，0 = 回退 HSI/2 —— USB 必须用 HSE */
volatile uint32_t g_clock_hse = 0;

static void delay_loop(volatile uint32_t n)
{
    while (n--) __asm__ volatile ("nop");
}

/* 返回 1 = 用 HSE，0 = 用 HSI/2 */
static int pick_pll_source(void)
{
    uint32_t guard = 200000u;

    RCC_CTLR |= RCC_HSEON;
    while (!(RCC_CTLR & RCC_HSERDY) && guard--) { }
    if (RCC_CTLR & RCC_HSERDY) return 1;      /* 12MHz 晶振起振 */
    RCC_CTLR &= ~RCC_HSEON;                   /* 起不来就关掉 */
    return 0;
}

void clock_init_48m(void)
{
    uint32_t cfg;
    int use_hse;

    RCC_CTLR |= RCC_HSION;
    while (!(RCC_CTLR & RCC_HSIRDY)) { }

    /* 先切回 HSI 并关掉 PLL —— 如果上电时 SystemInit 已经启动过 PLL，
     * 不关掉的话后面写 PLLMULL/PLLSRC 不会生效（STM32 系通病）。 */
    RCC_CFGR0 = (RCC_CFGR0 & ~RCC_SW_MASK);
    while ((RCC_CFGR0 & RCC_SWS_MASK) != 0) { }
    RCC_CTLR &= ~RCC_PLLON;
    while (RCC_CTLR & RCC_PLLRDY) { }

    use_hse = pick_pll_source();

    /* 配置 PLL */
    cfg  = RCC_CFGR0;
    cfg &= ~(RCC_PLLSRC | RCC_PLLXTPRE | (0xFu << RCC_PLLMULL_POS));
    if (use_hse) {
        cfg |= RCC_PLLSRC;                              /* 12MHz */
        cfg |= (PLLMULL_X4 << RCC_PLLMULL_POS);         /* ×4  = 48MHz */
    } else {
        cfg |= (PLLMULL_X12 << RCC_PLLMULL_POS);        /* 4MHz ×12 = 48MHz */
    }
    cfg &= ~RCC_USBPRE_MASK;                             /* USB 时钟 = PLL/1（00），必须 48MHz */
    cfg &= ~((7u << RCC_PPRE1_POS) | (7u << RCC_PPRE2_POS));
    RCC_CFGR0 = cfg;

    /* 48MHz 需要 1 个 Flash 等待周期 */
    FLASH_ACTLR = (FLASH_ACTLR & ~0x7u) | 1u;

    RCC_CTLR |= RCC_PLLON;
    while (!(RCC_CTLR & RCC_PLLRDY)) { }

    RCC_CFGR0 = (RCC_CFGR0 & ~RCC_SW_MASK) | RCC_SW_PLL;
    while ((RCC_CFGR0 & RCC_SWS_MASK) != RCC_SWS_PLL) { }

    g_clock_hse = (uint32_t)use_hse;
    SystemCoreClock = 48000000u;
    delay_loop(100);
}

/* 基于 SystemCoreClock 的粗延时（约 1ms/单位） */
void delay_ms(uint32_t ms)
{
    volatile uint32_t per_ms = SystemCoreClock / 7000u;
    while (ms--) {
        volatile uint32_t i;
        for (i = 0; i < per_ms; i++) __asm__ volatile ("nop");
    }
}
