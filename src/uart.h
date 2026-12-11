/* ============================================================================
 * uart.h —— USART2 驱动（PA2=TX / PA3=RX，接板上 J6）
 *
 * 用途：作为 USB <-> 串口 桥的数据通道，同时也是"串口参数可配置"的对象。
 * ==========================================================================*/
#ifndef _UART_H
#define _UART_H

#include <stdint.h>

/* 数据位/停止位/校验 的组合 */
typedef enum {
    UART_8N1 = 0,
    UART_8N2,
    UART_8E1,
    UART_8O1,
} uart_fmt_t;

void uart_init(uint32_t baud, uart_fmt_t fmt);
void uart_set_baud(uint32_t baud);
void uart_set_fmt(uart_fmt_t fmt);
uint32_t uart_get_baud(void);
uart_fmt_t uart_get_fmt(void);
const char *uart_fmt_str(void);

int  uart_rx_ready(void);          /* 有数据返回 1 */
int  uart_getc(uint8_t *c);        /* 有数据返回 1 并写入 *c，否则 0 */
void uart_putc(uint8_t c);         /* 阻塞发送一个字节 */
void uart_write(const uint8_t *p, uint32_t n);
void uart_poll(void);              /* 主循环里调用：处理接收（当前为直读，保留接口） */

/* 自环自检：把 PA2(TX) 与 PA3(RX) 短接后，发一串数据并检查原样收回。
 * 返回 1 = 通过（说明波特率、引脚、收发都正常），0 = 失败 */
int uart_selftest(void);

#endif
