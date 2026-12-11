/********************************** (C) COPYRIGHT *******************************
 * File Name          : usb_endp.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2021/08/08
 * Description        : Endpoint routines
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/ 
#include "usb_lib.h"
#include "usb_desc.h"
#include "usb_mem.h"
#include "hw_config.h"
#include "usb_istr.h"
#include "usb_pwr.h"
#include "usb_prop.h"
#include "wch_uart.h"
#include <string.h>

volatile uint32_t g_cdc_out_bytes = 0;
volatile uint32_t g_cdc_out_pkts = 0;
uint8_t USBD_Endp3_Busy;
uint16_t USB_Rx_Cnt = 0; 
uint8_t HID_Buffer[DEF_USBD_MAX_PACK_SIZE];
/*********************************************************************
 * @fn      EP1_IN_Callback
 *
 * @brief  Endpoint 1 IN.
 *
 * @return  none
 */
void EP1_IN_Callback (void)
{ 
	
}

/*********************************************************************
 * @fn      EP2_OUT_Callback
 *
 * @brief  Endpoint 2 OUT.
 *
 * @return  none
 */
/* CDC 数据下行（主机 -> MCU）：存进自建环形缓冲，主循环轮询后从串口发出 */
#define CDC_RING_SZ 512
static uint8_t  cdc_ring[CDC_RING_SZ];
static volatile uint16_t cdc_head = 0, cdc_tail = 0;

void EP2_OUT_Callback (void)
{
    uint8_t  tmp[64];
    uint16_t len, i;

    len = GetEPRxCount(ENDP2);
    if (len > 64) len = 64;
    PMAToUserBufferCopy(tmp, GetEPRxAddr(ENDP2), len);

    for (i = 0; i < len; i++) {
        uint16_t nx = (uint16_t)((cdc_head + 1u) % CDC_RING_SZ);
        if (nx != cdc_tail) { cdc_ring[cdc_head] = tmp[i]; cdc_head = nx; }
    }
    g_cdc_out_bytes += len;
    g_cdc_out_pkts++;
    SetEPRxValid(ENDP2);
}

int cdc_get_byte(uint8_t *b)
{
    if (cdc_tail == cdc_head) return 0;
    *b = cdc_ring[cdc_tail];
    cdc_tail = (uint16_t)((cdc_tail + 1u) % CDC_RING_SZ);
    return 1;
}

int  cdc_tx_busy(void) { return USBD_Endp3_Busy; }

void cdc_send(const uint8_t *buf, uint16_t len)
{
    USB_SIL_Write(ENDP3, (uint8_t *)buf, len);
    SetEPTxValid(ENDP3);
    USBD_Endp3_Busy = 1;
}


/*********************************************************************
 * @fn      EP3_IN_Callback
 *
 * @brief  Endpoint 3 IN.
 *
 * @return  none
 */
void EP3_IN_Callback (void)
{ 
	USBD_Endp3_Busy = 0;
	Uart.USB_Up_IngFlag = 0x00;
    
}

/*********************************************************************
 * @fn      EP4_IN_Callback
 *
 * @brief  Endpoint 4 IN.
 *
 * @return  none
 */
void EP4_IN_Callback (void)
{ 
    
}

/*********************************************************************
 * @fn      EP4_OUT_Callback
 *
 * @brief  Endpoint 4 OUT.
 *
 * @return  none
 */
/* ---------------- HID 文本命令通道 ---------------- */

#define GPIOA_OUTDR (*(volatile uint32_t *)0x4001080Cu)

volatile uint32_t g_hid_pkts = 0;
volatile uint32_t g_hid_cmds = 0;
volatile uint32_t g_hid_last_len = 0;
static char cmd_line[64];
static int  cmd_len;

static void hid_reply(const char *s)
{
    uint16_t n = 0;
    while (s[n] && n < (DEF_USBD_MAX_PACK_SIZE - 1)) { HID_Buffer[n] = (uint8_t)s[n]; n++; }
    while (n < DEF_USBD_MAX_PACK_SIZE) { HID_Buffer[n++] = 0; }   /* 补零到 64 字节 */
    USB_SIL_Write(ENDP4, HID_Buffer, DEF_USBD_MAX_PACK_SIZE);
    SetEPTxValid(ENDP4);
}

static int port_pin(int idx)
{
    return (idx == 1) ? 0 : (idx == 2) ? 1 : (idx == 3) ? 4 : -1;
}

static void hid_exec(char *line)
{
    char resp[64];
    int n = 0, i = 0;
    *(volatile uint32_t *)0x20002008u = (uint32_t)(uint8_t)line[0] | ((uint32_t)(uint8_t)line[1] << 8) | ((uint32_t)(uint8_t)line[2] << 16) | ((uint32_t)(uint8_t)line[3] << 24);

    /* 转大写 */
    while (line[i]) { if (line[i] >= 'a' && line[i] <= 'z') line[i] -= 32; i++; }

    if (!strncmp(line, "STATUS", 6)) {
        n += (int)strlen("PORT1="); strcpy(resp, "PORT1=");
        strcat(resp, (GPIOA_OUTDR & (1u<<0)) ? "ON" : "OFF");
        strcat(resp, " PORT2="); strcat(resp, (GPIOA_OUTDR & (1u<<1)) ? "ON" : "OFF");
        strcat(resp, " PORT3="); strcat(resp, (GPIOA_OUTDR & (1u<<4)) ? "ON" : "OFF");
        strcat(resp, " EXT=");   strcat(resp, (GPIOA_OUTDR & (1u<<6)) ? "ON" : "OFF");
        strcat(resp, "\r\n");
        hid_reply(resp);
    }
    else if (!strncmp(line, "PORT ", 5)) {
        int idx = line[5] - '0';
        int pin = port_pin(idx);
        if (pin < 0) { hid_reply("ERR PORT\r\n"); return; }
        if (strstr(line, "OFF")) { GPIOA_OUTDR &= ~(1u << pin); hid_reply("OK\r\n"); }
        else if (strstr(line, "ON")) { GPIOA_OUTDR |= (1u << pin); hid_reply("OK\r\n"); }
        else hid_reply("ERR ARG\r\n");
    }
    else if (!strncmp(line, "EXT ", 4)) {
        if (strstr(line, "OFF")) { GPIOA_OUTDR &= ~(1u << 6); hid_reply("OK\r\n"); }
        else if (strstr(line, "ON")) { GPIOA_OUTDR |= (1u << 6); hid_reply("OK\r\n"); }
        else hid_reply("ERR ARG\r\n");
    }
    else if (!strncmp(line, "BOOT", 4)) { hid_reply("OK REBOOT\r\n"); Delay_Ms(50); NVIC_SystemReset(); }
    else if (!strncmp(line, "VER", 3))  { hid_reply("AI-USB-HUB HID-1.0\r\n"); }
    else if (!strncmp(line, "HELP", 4)) { hid_reply("PORT n ON|OFF / EXT ON|OFF / STATUS / VER\r\n"); }
    else { hid_reply("ERR CMD\r\n"); }
    (void)n;
}

void EP4_OUT_Callback (void)
{
    uint16_t cnt, start = 0;
    cnt = USB_SIL_Read(ENDP4, HID_Buffer);
    g_hid_pkts++;
    g_hid_last_len = cnt;
    if (cnt > 64) cnt = 64;

    /* 去掉尾部 0x00 / 换行 */
    while (cnt > 0 && (HID_Buffer[cnt - 1] == 0x00 ||
                       HID_Buffer[cnt - 1] == '\r' ||
                       HID_Buffer[cnt - 1] == '\n')) cnt--;

    /* 跳过前导报告 ID（本设备未用报告 ID，主机发 0x00） */
    if (cnt > 0 && HID_Buffer[0] == 0x00) start = 1;

    if (cnt > start) {
        HID_Buffer[cnt] = 0;
        hid_exec((char *)&HID_Buffer[start]);
        g_hid_cmds++;
    }

    SetEPRxValid( ENDP4 );
}

/*********************************************************************
 * @fn      USBD_ENDPx_DataUp
 *
 * @brief  USBD ENDPx DataUp Function
 * 
 * @param   endp - endpoint num.
 *          *pbuf - A pointer points to data.
 *          len - data length to transmit.
 * 
 * @return  data up status.
 */
uint8_t USBD_ENDPx_DataUp( uint8_t endp, uint8_t *pbuf, uint16_t len )
{
	if( endp == ENDP3 )
	{
		if (USBD_Endp3_Busy)
		{
			return USB_ERROR;
		}
		USB_SIL_Write( EP3_IN, pbuf, len );
		USBD_Endp3_Busy = 1;
		SetEPTxStatus( ENDP3, EP_TX_VALID );
	}
	else
	{
		return USB_ERROR;
	}
	return USB_SUCCESS;
}

/* 保活：定期发一个空报告，防止 Windows 因空闲而挂起本设备 */
void hid_keepalive(void)
{
    uint16_t i;
    for (i = 0; i < DEF_USBD_MAX_PACK_SIZE; i++) HID_Buffer[i] = 0;
    USB_SIL_Write(ENDP4, HID_Buffer, DEF_USBD_MAX_PACK_SIZE);
    SetEPTxValid(ENDP4);
}
