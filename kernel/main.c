#include <stdint.h>

#define UART_BASE 0x09000000UL

#define UART_DR   (*(volatile uint32_t *)(UART_BASE + 0x00))
#define UART_FR   (*(volatile uint32_t *)(UART_BASE + 0x18))
#define UART_IBRD (*(volatile uint32_t *)(UART_BASE + 0x24))
#define UART_FBRD (*(volatile uint32_t *)(UART_BASE + 0x28))
#define UART_LCRH (*(volatile uint32_t *)(UART_BASE + 0x2C))
#define UART_CR   (*(volatile uint32_t *)(UART_BASE + 0x30))

#define UART_TXFF (1U << 5)

static void uart_init(void) {
    UART_CR = 0;
    UART_IBRD = 13;
    UART_FBRD = 1;
    UART_LCRH = 0x70;
    UART_CR = 0x301;
}

static void uart_putc(char c) {
    while (UART_FR & UART_TXFF) {
        __asm__ volatile("nop");
    }

    UART_DR = (uint32_t)c;
}

static void uart_print(const char *s) {
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');

        uart_putc(*s++);
    }
}

void kernel_main(void) {
    uart_init();

    uart_print("\n");
    uart_print("============================\n");
    uart_print("          ONE OS\n");
    uart_print("============================\n");
    uart_print("Independent ARM64 Kernel\n");
    uart_print("Architecture: ARM64\n");
    uart_print("Platform: QEMU virt\n");
    uart_print("Kernel initialization: OK\n");
    uart_print("\n");
    uart_print("Welcome to ONE OS!\n");

    while (1) {
        __asm__ volatile("wfe");
    }
}
