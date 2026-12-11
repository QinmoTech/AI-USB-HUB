/* Bootloader 用到的桩：
 * 官方 usb_prop.c 里有 CDC 相关引用（Uart 结构、UART2_USB_Init），
 * bootloader 不需要串口，这里提供最小定义，避免把整个 wch_uart.c 拉进来。
 */

#include "wch_uart.h"
#include "usb_lib.h"
#include "usb_desc.h"
#include <stdint.h>

volatile UART_CTL Uart;

void UART2_USB_Init(void) { }

/* 应用里这两个定义在 usb_endp.c，bootloader 不编译那个文件，这里补上 */
uint8_t HID_Buffer[DEF_USBD_MAX_PACK_SIZE];
uint8_t USBD_Endp3_Busy;

