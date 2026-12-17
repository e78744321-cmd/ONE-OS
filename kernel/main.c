
#include <stdint.h>

#define UART_BASE 0x09000000UL

#define UART_DR   (*(volatile uint32_t *)(UART_BASE + 0x00))
#define UART_FR   (*(volatile uint32_t *)(UART_BASE + 0x18))
#define UART_IBRD (*(volatile uint32_t *)(UART_BASE + 0x24))
#define UART_FBRD (*(volatile uint32_t *)(UART_BASE + 0x28))
#define UART_LCRH (*(volatile uint32_t *)(UART_BASE + 0x2C))
#define UART_CR   (*(volatile uint32_t *)(UART_BASE + 0x30))

#define UART_TXFF (1U << 5)
#define UART_RXFE (1U << 4)

#define INPUT_SIZE 64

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

static char uart_getc(void) {
    while (UART_FR & UART_RXFE) {
        __asm__ volatile("nop");
    }
    return (char)(UART_DR & 0xFF);
}

static void print(const char *s) {
    while (*s) {
        if (*s == '\n') uart_putc('\r');
        uart_putc(*s++);
    }
}

static int equals(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static void clear_screen(void) {
    print("\033[2J\033[H");
}

static void command(const char *cmd) {
    if (equals(cmd, "help")) {
        print("\nONE OS commands:\n");
        print("  help     - Show commands\n");
        print("  about    - System information\n");
        print("  version  - Kernel version\n");
        print("  mem      - Memory information\n");
        print("  clear    - Clear terminal\n");
        print("  reboot   - Reboot status\n");
    }
    else if (equals(cmd, "about")) {
        print("\nONE OS\n");
        print("Independent ARM64 Operating System\n");
        print("Platform: QEMU virt\n");
        print("Kernel: ONE OS v0.2\n");
    }
    else if (equals(cmd, "version")) {
        print("\nONE OS Kernel v0.2\n");
    }
    else if (equals(cmd, "mem")) {
        print("\nMemory configuration:\n");
        print("QEMU RAM: 256 MiB (configured)\n");
        print("Memory manager: not implemented yet\n");
    }
    else if (equals(cmd, "clear")) {
        clear_screen();
    }
    else if (equals(cmd, "reboot")) {
        print("\nReboot is not implemented yet.\n");
    }
    else if (equals(cmd, "")) {
        return;
    }
    else {
        print("\nUnknown command: ");
        print(cmd);
        print("\nType 'help' for commands.\n");
    }
}

static void shell(void) {
    char input[INPUT_SIZE];

    print("\nWelcome to ONE OS Shell!\n");
    print("Type 'help' to see commands.\n\n");

    while (1) {
        print("oneos> ");

        uint32_t pos = 0;

        while (1) {
            char c = uart_getc();

            if (c == '\r' || c == '\n') {
                uart_putc('\n');
                input[pos] = '\0';
                break;
            }

            if (c == 8 || c == 127) {
                if (pos > 0) {
                    pos--;
                    print("\b \b");
                }
                continue;
            }

            if (c >= 32 && c <= 126 && pos < INPUT_SIZE - 1) {
                input[pos++] = c;
                uart_putc(c);
            }
        }

        command(input);
        print("\n");
    }
}

void kernel_main(void) {
    uart_init();

    print("\n");
    print("============================\n");
    print("          ONE OS\n");
    print("============================\n");
    print("Independent ARM64 Kernel\n");
    print("Kernel initialization: OK\n");

    shell();

    while (1) {
        __asm__ volatile("wfe");
    }
}
