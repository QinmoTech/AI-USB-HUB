/* 桩函数集合：
 *   - SystemInit：官方启动文件会调用它。这里留空，因为时钟由我们自己的
 *     clock_init_48m() 配置（官方 SystemInit 是按 8MHz 晶振设计的，
 *     本板是 12MHz，用它反而会算错）。
 *   - printf/puts/putchar：官方驱动里的调试输出，全部丢弃，
 *     否则会链接 newlib 的 printf 并撑爆 32KB Flash。
 */

#include <stddef.h>

void SystemInit(void) { }

int printf(const char *fmt, ...) { (void)fmt; return 0; }
int puts(const char *s) { (void)s; return 0; }
int putchar(int c) { (void)c; return 0; }
