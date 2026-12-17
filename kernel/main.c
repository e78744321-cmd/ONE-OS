
#include <stdint.h>
#include <stddef.h>

#define UART_BASE 0x09000000UL

#define RAM_FALLBACK_BASE 0x40000000ULL
#define RAM_FALLBACK_SIZE (256ULL * 1024 * 1024)

#define PAGE_SIZE 4096ULL
#define MAX_RAM_SIZE (1024ULL * 1024 * 1024)
#define MAX_PAGES (MAX_RAM_SIZE / PAGE_SIZE)
#define BITMAP_SIZE (MAX_PAGES / 8)

#define INPUT_SIZE 64
#define ALLOC_SLOTS 16

#define UART_DR   (*(volatile uint32_t *)(UART_BASE + 0x00))
#define UART_FR   (*(volatile uint32_t *)(UART_BASE + 0x18))
#define UART_IBRD (*(volatile uint32_t *)(UART_BASE + 0x24))
#define UART_FBRD (*(volatile uint32_t *)(UART_BASE + 0x28))
#define UART_LCRH (*(volatile uint32_t *)(UART_BASE + 0x2C))
#define UART_CR   (*(volatile uint32_t *)(UART_BASE + 0x30))

#define UART_TXFF (1U << 5)
#define UART_RXFE (1U << 4)

#define FDT_MAGIC 0xD00DFEED
#define FDT_BEGIN_NODE 1
#define FDT_END_NODE 2
#define FDT_PROP 3
#define FDT_NOP 4
#define FDT_END 9

extern char __kernel_end;

volatile uint64_t boot_dtb;

static uint8_t page_bitmap[BITMAP_SIZE];

static uint64_t ram_base;
static uint64_t ram_size;
static uint64_t total_pages;
static uint64_t allocated_pages;

static int dtb_detected;

static uint64_t allocations[ALLOC_SLOTS];

/* =========================
   UART DRIVER
   ========================= */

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
        if (*s == '\n') {
            uart_putc('\r');
        }

        uart_putc(*s++);
    }
}

/* =========================
   STRING FUNCTIONS
   ========================= */

static int equals(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) {
            return 0;
        }

        a++;
        b++;
    }

    return *a == *b;
}

static int starts_with(const char *s, const char *prefix) {
    while (*prefix) {
        if (*s++ != *prefix++) {
            return 0;
        }
    }

    return 1;
}

/* =========================
   NUMBER FUNCTIONS
   ========================= */

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint64_t read_cells(const uint8_t *p, uint32_t cells) {
    uint64_t value = 0;

    for (uint32_t i = 0; i < cells && i < 2; i++) {
        value = (value << 32) | read_be32(p + i * 4);
    }

    return value;
}

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

static void print_u64(uint64_t value) {
    char buffer[24];
    int i = 0;

    if (value == 0) {
        uart_putc('0');
        return;
    }

    while (value && i < 23) {
        buffer[i++] = (char)('0' + value % 10);
        value /= 10;
    }

    while (i > 0) {
        uart_putc(buffer[--i]);
    }
}

static void print_hex(uint64_t value) {
    static const char digits[] = "0123456789ABCDEF";

    print("0x");

    int started = 0;

    for (int shift = 60; shift >= 0; shift -= 4) {
        uint32_t digit = (uint32_t)((value >> shift) & 0xF);

        if (digit || started || shift == 0) {
            uart_putc(digits[digit]);
            started = 1;
        }
    }
}

/* =========================
   DEVICE TREE
   ========================= */

static int detect_ram_from_dtb(
    uint64_t dtb,
    uint64_t *base,
    uint64_t *size
) {
    if (!dtb) {
        return 0;
    }

    const uint8_t *fdt =
        (const uint8_t *)(uintptr_t)dtb;

    if (read_be32(fdt) != FDT_MAGIC) {
        return 0;
    }

    uint32_t total_size = read_be32(fdt + 4);
    uint32_t struct_offset = read_be32(fdt + 8);
    uint32_t strings_offset = read_be32(fdt + 12);
    uint32_t struct_size = read_be32(fdt + 36);

    if (total_size < 40 ||
        struct_offset >= total_size ||
        strings_offset >= total_size ||
        struct_size > total_size - struct_offset) {
        return 0;
    }

    const uint8_t *p = fdt + struct_offset;
    const uint8_t *end = p + struct_size;

    const char *strings =
        (const char *)(fdt + strings_offset);

    uint32_t address_cells = 2;
    uint32_t size_cells = 2;

    int depth = 0;
    int memory_node = 0;
    int found = 0;

    while (p + 4 <= end) {
        uint32_t token = read_be32(p);
        p += 4;

        if (token == FDT_BEGIN_NODE) {
            const char *name = (const char *)p;

            while (p < end && *p) {
                p++;
            }

            if (p >= end) {
                return 0;
            }

            p++;

            while (((uintptr_t)p & 3) && p < end) {
                p++;
            }

            if (depth == 1) {
                memory_node =
                    starts_with(name, "memory@") ||
                    equals(name, "memory");
            }

            depth++;
        }

        else if (token == FDT_END_NODE) {
            if (depth > 0) {
                depth--;
            }

            if (depth == 1) {
                memory_node = 0;
            }
        }

        else if (token == FDT_PROP) {
            if (p + 8 > end) {
                return 0;
            }

            uint32_t length = read_be32(p);
            uint32_t name_offset = read_be32(p + 4);

            p += 8;

            if (length > (uint32_t)(end - p)) {
                return 0;
            }

            if (name_offset >= total_size - strings_offset) {
                return 0;
            }

            const char *name = strings + name_offset;
            const uint8_t *value = p;

            if (depth == 1 &&
                equals(name, "#address-cells") &&
                length >= 4) {
                address_cells = read_be32(value);
            }

            if (depth == 1 &&
                equals(name, "#size-cells") &&
                length >= 4) {
                size_cells = read_be32(value);
            }

            if (depth == 2 &&
                memory_node &&
                equals(name, "reg")) {

                if ((address_cells == 1 || address_cells == 2) &&
                    (size_cells == 1 || size_cells == 2) &&
                    length >= (address_cells + size_cells) * 4) {

                    *base = read_cells(value, address_cells);

                    *size = read_cells(
                        value + address_cells * 4,
                        size_cells
                    );

                    if (*size != 0) {
                        found = 1;
                    }
                }
            }

            p += length;

            while (((uintptr_t)p & 3) && p < end) {
                p++;
            }
        }

        else if (token == FDT_NOP) {
            continue;
        }

        else if (token == FDT_END) {
            break;
        }

        else {
            return 0;
        }
    }

    return found;
}

/* =========================
   PHYSICAL MEMORY BITMAP
   ========================= */

static void bitmap_set(uint64_t page) {
    page_bitmap[page / 8] |=
        (uint8_t)(1U << (page % 8));
}

static void bitmap_clear(uint64_t page) {
    page_bitmap[page / 8] &=
        (uint8_t)~(1U << (page % 8));
}

static int bitmap_test(uint64_t page) {
    return (page_bitmap[page / 8] >> (page % 8)) & 1;
}

static void reserve_region(uint64_t address, uint64_t size) {
    if (!size || address < ram_base) {
        return;
    }

    uint64_t start =
        (address - ram_base) / PAGE_SIZE;

    uint64_t end_address = address + size;

    if (end_address < address) {
        return;
    }

    uint64_t end =
        (end_address - ram_base + PAGE_SIZE - 1) /
        PAGE_SIZE;

    if (start >= total_pages) {
        return;
    }

    if (end > total_pages) {
        end = total_pages;
    }

    for (uint64_t i = start; i < end; i++) {
        bitmap_set(i);
    }
}

/* =========================
   MEMORY INITIALIZATION
   ========================= */

static void memory_init(void) {
    uint64_t detected_base = 0;
    uint64_t detected_size = 0;

    dtb_detected = detect_ram_from_dtb(
        boot_dtb,
        &detected_base,
        &detected_size
    );

    if (dtb_detected) {
        ram_base = detected_base;
        ram_size = detected_size;
    }
    else {
        ram_base = RAM_FALLBACK_BASE;
        ram_size = RAM_FALLBACK_SIZE;
    }

    if (ram_size > MAX_RAM_SIZE) {
        ram_size = MAX_RAM_SIZE;
    }

    total_pages = ram_size / PAGE_SIZE;

    for (uint64_t i = 0; i < BITMAP_SIZE; i++) {
        page_bitmap[i] = 0xFF;
    }

    uint64_t kernel_end =
        (uint64_t)(uintptr_t)&__kernel_end;

    uint64_t first_free = 0;

    if (kernel_end > ram_base) {
        first_free =
            align_up(kernel_end - ram_base, PAGE_SIZE) /
            PAGE_SIZE;
    }

    if (first_free > total_pages) {
        first_free = total_pages;
    }

    for (uint64_t i = first_free; i < total_pages; i++) {
        bitmap_clear(i);
    }

    if (dtb_detected && boot_dtb) {
        const uint8_t *fdt =
            (const uint8_t *)(uintptr_t)boot_dtb;

        uint64_t dtb_size = read_be32(fdt + 4);

        reserve_region(boot_dtb, dtb_size);
    }

    allocated_pages = 0;

    for (int i = 0; i < ALLOC_SLOTS; i++) {
        allocations[i] = 0;
    }
}

/* =========================
   PAGE ALLOCATOR
   ========================= */

static uint64_t alloc_page(void) {
    for (uint64_t i = 0; i < total_pages; i++) {
        if (!bitmap_test(i)) {
            bitmap_set(i);
            allocated_pages++;

            return ram_base + i * PAGE_SIZE;
        }
    }

    return 0;
}

static int release_page(uint64_t address) {
    if (address < ram_base) {
        return 0;
    }

    if (address & (PAGE_SIZE - 1)) {
        return 0;
    }

    uint64_t page =
        (address - ram_base) / PAGE_SIZE;

    if (page >= total_pages) {
        return 0;
    }

    if (!bitmap_test(page)) {
        return 0;
    }

    bitmap_clear(page);

    if (allocated_pages > 0) {
        allocated_pages--;
    }

    return 1;
}

static uint64_t count_used_pages(void) {
    uint64_t used = 0;

    for (uint64_t i = 0; i < total_pages; i++) {
        if (bitmap_test(i)) {
            used++;
        }
    }

    return used;
}

/* =========================
   MEMORY INFORMATION
   ========================= */

static void print_memory(void) {
    uint64_t used_pages = count_used_pages();
    uint64_t free_pages = total_pages - used_pages;

    print("\nONE OS Memory Manager\n");
    print("---------------------\n");

    print("RAM detection: ");

    if (dtb_detected) {
        print("Device Tree\n");
    }
    else {
        print("QEMU fallback configuration\n");
    }

    print("RAM base: ");
    print_hex(ram_base);
    print("\n");

    print("Total RAM: ");
    print_u64(ram_size / (1024 * 1024));
    print(" MiB\n");

    print("Page size: ");
    print_u64(PAGE_SIZE);
    print(" bytes\n");

    print("Total pages: ");
    print_u64(total_pages);
    print("\n");

    print("Used pages: ");
    print_u64(used_pages);
    print("\n");

    print("Allocated pages: ");
    print_u64(allocated_pages);
    print("\n");

    print("Free pages: ");
    print_u64(free_pages);
    print("\n");

    print("Free RAM: ");
    print_u64((free_pages * PAGE_SIZE) / 1024);
    print(" KiB\n");
}

/* =========================
   TERMINAL
   ========================= */

static void clear_screen(void) {
    print("\033[2J\033[H");
}

/* =========================
   COMMANDS
   ========================= */

static void shell_command(const char *cmd) {

    if (equals(cmd, "help")) {
        print("\nONE OS commands:\n");
        print(" help    - Show commands\n");
        print(" about   - System information\n");
        print(" version - Kernel version\n");
        print(" mem     - Memory statistics\n");
        print(" alloc   - Allocate one page\n");
        print(" free    - Release last allocated page\n");
        print(" clear   - Clear terminal\n");
    }

    else if (equals(cmd, "about")) {
        print("\nONE OS\n");
        print("Independent ARM64 Operating System\n");
        print("Platform: QEMU virt\n");
        print("Kernel: v0.3\n");
    }

    else if (equals(cmd, "version")) {
        print("\nONE OS Kernel v0.3\n");
    }

    else if (equals(cmd, "mem")) {
        print_memory();
    }

    else if (equals(cmd, "alloc")) {
        int slot = -1;

        for (int i = 0; i < ALLOC_SLOTS; i++) {
            if (allocations[i] == 0) {
                slot = i;
                break;
            }
        }

        if (slot < 0) {
            print("\nAllocation slots are full.\n");
            return;
        }

        uint64_t address = alloc_page();

        if (!address) {
            print("\nOut of physical memory!\n");
        }
        else {
            allocations[slot] = address;

            print("\nAllocated page at ");
            print_hex(address);
            print("\n");
        }
    }

    else if (equals(cmd, "free")) {
        int slot = -1;

        for (int i = ALLOC_SLOTS - 1; i >= 0; i--) {
            if (allocations[i] != 0) {
                slot = i;
                break;
            }
        }

        if (slot < 0) {
            print("\nNo allocated page to release.\n");
        }
        else {
            uint64_t address = allocations[slot];

            if (release_page(address)) {
                allocations[slot] = 0;

                print("\nReleased page at ");
                print_hex(address);
                print("\n");
            }
            else {
                print("\nRelease failed.\n");
            }
        }
    }

    else if (equals(cmd, "clear")) {
        clear_screen();
    }

    else if (equals(cmd, "")) {
        return;
    }

    else {
        print("\nUnknown command: ");
        print(cmd);
        print("\nType 'help'.\n");
    }
}

/* =========================
   SHELL
   ========================= */

static void shell(void) {
    char input[INPUT_SIZE];

    print("\nWelcome to ONE OS Shell v0.3!\n");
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

            if (c >= 32 &&
                c <= 126 &&
                pos < INPUT_SIZE - 1) {

                input[pos++] = c;

                uart_putc(c);
            }
        }

        shell_command(input);

        print("\n");
    }
}

/* =========================
   KERNEL ENTRY
   ========================= */

void kernel_main(void) {
    uart_init();

    print("\n");
    print("============================\n");
    print("          ONE OS\n");
    print("============================\n");

    memory_init();

    print("ARM64 Kernel: OK\n");
    print("Memory Manager: initialized\n");

    shell();

    while (1) {
        __asm__ volatile("wfe");
    }
}
