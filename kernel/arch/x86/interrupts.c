#include "interrupts.h"
#include "common/ringbuffer.h"
#include "common/utils.h"
#include "drivers/keyboard.h"
#include "fs/syscalls.h"
#include "memory/mem_utils.h"
#include "sched/scheduling.h"
#include "sched/threading.h"
#include <stddef.h>

#define SYS_CONSOLE_WRITE 0
#define SYS_CONSOLE_READ 1
#define SYS_CONSOLE_ERR 2
#define SYS_KEYBR_GETCH 3
#define SYS_FS_CREAT 4
#define SYS_FS_MKDIR 5
#define SYS_FS_OPEN 6
#define SYS_FS_CLOSE 7
#define SYS_FS_READ 8
#define SYS_FS_WRITE 9
#define SYS_FS_LSEEK 10
#define SYS_FS_UNLINK 11
#define SYS_FS_READDIR 12
#define SYS_FS_CHMOD 13
#define SYS_THREAD_CREATE 14
#define SYS_THREAD_WAIT 15
#define SYS_THREAD_EXIT 16
#define SYS_CLS 17
#define SYS_REWIND_DIR 18

typedef struct InterruptFrame {
  uint32_t ss, gs, fs, es, ds;
  uint32_t edi, esi, ebp, esp_unused;
  uint32_t ebx, edx, ecx, eax;
  uint32_t eip, cs, eflags;
} InterruptFrame;

__attribute__((aligned(0x10))) static idt_entry_t idt[256];
static idtr_t idtr;
static uintptr_t idle_esp;
__attribute__((noreturn)) void exception_handler(void);
void exception_handler() { _halt_routine(); }

__attribute__((noreturn)) void
page_fault_handler(uint32_t address, uint32_t error, uint32_t instruction);

void page_fault_handler(uint32_t address, uint32_t error,
                        uint32_t instruction) {
  clear_screen();
  print("PAGE FAULT\n", 12);
  print("Virtual address (CR2): ", 7);
  print_hex(address);
  print("\nInstruction (EIP): ", 7);
  print_hex(instruction);
  print("\nError code: ", 7);
  print_hex(error);
  print("\nCause: ", 7);
  print((error & 1u) ? "protection violation" : "page not present", 7);
  print("\nAccess: ", 7);
  print((error & 2u) ? "write" : "read", 7);
  print("\nPrivilege: ", 7);
  print((error & 4u) ? "user" : "supervisor", 7);
  if (error & 8u)
    print("\nReserved paging bit was set", 12);
  print("\nCPU halted.\n", 7);
  screen_copy();
  _halt_routine();
}

extern const uintptr_t isr_stub_table[32];
extern void irq0_stub(void);
extern void irq1_stub(void);
extern void reschedule_stub(void);
extern void syscall_stub(void);
extern void block_intr_stub(void);

static uint64_t ticks = 0;
static Thread *pending_reap;

// getter for private tick count variable
uint64_t get_ticks() { return ticks; }

/**
 * Populate IDT with the addresses to the reserved ISR stubs
 *
 *
 * Also add handler stubs for:
 * - IRQ 0, i.e. our timer interrupt
 * - interrupt vector 48, our custom interrupt that fires whenever
 *   a task finishes execution before its scheduled
 *   deadline
 *
 * */
void idt_init(void) {
  uintptr_t isr_addr;

  for (int i = 0; i < 32; i++) {
    isr_addr = isr_stub_table[i];

    // 10001110
    // present bit (1): set to 1
    // privilige level (00): set to 0 (i.e. ring 0)
    // 0 (reservedf)
    // gate type (1110) // 32 bit interupt gate

    idt[i] = (idt_entry_t){
        .isr_low = (uint16_t)isr_addr,
        .reserved = 0,
        .kernel_cs = 0x08,
        .attributes = 0x8E,
        .isr_high = (uint16_t)(isr_addr >> 16),
    };
  }

  uintptr_t irq0_addr = (uintptr_t)&irq0_stub;
  uintptr_t irq1_addr = (uintptr_t)&irq1_stub;
  uintptr_t reschedule_stub_addr = (uintptr_t)&reschedule_stub;
  uintptr_t syscall_stub_addr = (uintptr_t)&syscall_stub;
  uintptr_t trigger_block_stub_addr = (uintptr_t)&block_intr_stub;

  // irq &irq0_stub0
  idt[32] = (idt_entry_t){
      .isr_low = (uint16_t)irq0_addr,
      .reserved = 0,
      .kernel_cs = 0x08,
      .attributes = 0x8E,
      .isr_high = (uint16_t)(irq0_addr >> 16),
  };

  idt[0x30] = (idt_entry_t){
      .isr_low = (uint16_t)reschedule_stub_addr,
      .reserved = 0,
      .kernel_cs = 0x08,
      .attributes = 0x8E,
      .isr_high = (uint16_t)(reschedule_stub_addr >> 16),
  };

  idt[0x31] = (idt_entry_t){.isr_low = (uint16_t)syscall_stub_addr,
                            .reserved = 0,
                            .kernel_cs = 0x08,
                            .attributes = 0xEE,
                            .isr_high = (uint16_t)(syscall_stub_addr >> 16)};

  // irq1, i.e. keyboard
  idt[33] = (idt_entry_t){.isr_low = (uint16_t)irq1_addr,
                          .reserved = 0,
                          .kernel_cs = 0x08,
                          .attributes = 0x8E,
                          .isr_high = (uint16_t)(irq1_addr >> 16)};

  idt[0x32] =
      (idt_entry_t){.isr_low = (uint16_t)trigger_block_stub_addr,
                    .reserved = 0,
                    .kernel_cs = 0x08,
                    .attributes = 0x8E,
                    .isr_high = (uint16_t)(trigger_block_stub_addr >> 16)};

  idtr.base = (uint32_t)(uintptr_t)&idt[0];
  idtr.limit = sizeof(idt) - 1;

  keyboard_init();
  _load_idt(&idtr);
}

/*
 * Initialise PIT to a frequency of 1kHz,
 * and set mode to read back command mode
 *
 * */
void init_pit(void) {
  uint32_t divisor = 1193182 / 1000;
  // setting mode of PIT to be square wave mode
  outb(0x43, 0x36);
  // setting up our frequency for channel 0
  outb(0x40, (uint8_t)(divisor & 0xFF));
  outb(0x40, (uint8_t)((divisor >> 8) & 0xFF)); // High byte
}

/*
 * Getter for timer ticks
 *
 * Preserve flag status before disabling maskeable
 * interrupts, returns the no. of ticks
 * observed by kernel
 * */
uint64_t timer_ticks(void) {
  uint32_t flags;
  __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags)::"memory");

  uint64_t now = ticks;

  __asm__ volatile("pushl %0; popfl" ::"r"(flags) : "memory", "cc");
  return now;
}

/* Save context before policy updates; reclaim only after switching away. */
static uintptr_t dispatch(uintptr_t saved_esp, bool timer_interrupt,
                          bool block_intr) {
  if (pending_reap != NULL) {
    destroy_thread(pending_reap);
    pending_reap = NULL;
  }
  Thread *previous = get_curr_running_thread();
  if (previous != NULL)
    previous->stack_pointer = saved_esp;
  else
    idle_esp = saved_esp;

  if (timer_interrupt)
    scheduler_tick();
  else if (!block_intr)
    scheduler_thread_exit();

  Thread *next = schedule(ticks);
  if (previous != NULL && previous->status == TERMINATED)
    pending_reap = previous;

  if (next != NULL) {
    tss_set_kernel_stack(next->original_stack_top);
    return next->stack_pointer;
  }

  return idle_esp;
}

/*
 * Syscall convention:
 * Syscall number / identifier in EAX
 * Syscall arg 1 in EBX
 * Syscall arg 2 in ECX
 * Syscall arg 3 in EDX
 * */
uintptr_t syscall_handler(InterruptFrame *f) {
  uint32_t syscall_num = f->eax;
  switch (syscall_num) {
  case SYS_CONSOLE_WRITE: {
    char *buf = (char *)(uintptr_t)f->ebx;
    size_t l = (size_t)f->ecx;
    for (size_t i = 0; i < l; ++i)
      put_character((uint8_t)buf[i], 7);

    screen_copy();
    f->eax = l;
  } break;

  case SYS_CONSOLE_ERR: {
    char *buf = (char *)(uintptr_t)f->ebx;
    size_t l = (size_t)f->ecx;
    char err_prefix[] = "ERR: ";
    for (size_t i = 0; i < sizeof(err_prefix) - 1; i++) {
      put_character((uint8_t)err_prefix[i], 12);
    }
    for (size_t i = 0; i < l; ++i)
      put_character((uint8_t)buf[i], 7);

    screen_copy();
    f->eax = l;
  } break;

  case SYS_KEYBR_GETCH: {
    f->eax = (unsigned char)keyboard_read_char();
    break;
  }

  case SYS_FS_CREAT: {
    char *buf = (char *)(uintptr_t)f->ebx;
    f->eax = sys_creat(buf);
    break;
  }

  case SYS_FS_MKDIR: {
    char *buf = (char *)(uintptr_t)f->ebx;
    f->eax = sys_mkdir(buf);
    break;
  }

  case SYS_FS_OPEN: {
    char *buf = (char *)(uintptr_t)f->ebx;
    f->eax = sys_open(buf);
    break;
  }

  case SYS_FS_CLOSE: {
    int fd = f->ebx;
    f->eax = sys_close(fd);
    break;
  }

  case SYS_FS_READ: {
    int fd = f->ebx;
    char *buf = (char *)(uintptr_t)f->ecx;
    int n = f->edx;
    f->eax = sys_read(fd, buf, n);
    break;
  }

  case SYS_FS_WRITE: {
    int fd = f->ebx;
    char *buf = (char *)(uintptr_t)f->ecx;
    int n = f->edx;

    f->eax = sys_write(fd, buf, n);
    break;
  }

  case SYS_FS_LSEEK: {
    int fd = f->ebx;
    int offset = f->ecx;
    f->eax = sys_lseek(fd, offset);
    break;
  }

  case SYS_FS_UNLINK: {
    char *buf = (char *)(uintptr_t)f->ebx;
    f->eax = sys_unlink(buf);
    break;
  }

  case SYS_FS_READDIR: {
    int fd = f->ebx;
    char *buf = (char *)(uintptr_t)f->ecx;
    f->eax = sys_readdir(fd, buf);
    break;
  }

  case SYS_FS_CHMOD: {
    char *buf = (char *)(uintptr_t)f->ebx;
    int r = f->ecx;
    int w = f->edx;
    AccessMode m = {.read = r == 1 ? true : false,
                    .write = w == 1 ? true : false};

    f->eax = sys_chmod(buf, m);
    break;
  }
  case SYS_THREAD_CREATE: {
    ThreadFunction entry = (ThreadFunction)(uintptr_t)f->ebx;
    void *arg = (void *)(uintptr_t)f->ecx;
    uintptr_t thread_exit_addr = f->edx;

    ThreadArgs_t args = {
        .args = arg,
        .priority = MEDIUM,
    };

    f->eax = (uint32_t)user_thread_create(entry, &args, thread_exit_addr);
    break;
  }

  case SYS_THREAD_WAIT:
    f->eax = (uint32_t)thread_wait((ThreadID)f->ebx);
    break;

  case SYS_THREAD_EXIT:
    return dispatch((uintptr_t)f, false, false);

  case SYS_CLS:
    clear_screen();
    screen_copy();
    break;

  case SYS_REWIND_DIR: {
    int fd = f->ebx;
    f->eax = sys_rewind_dir(fd);
    break;
  }

  default:
    f->eax = (uint32_t)-1; // 0xFFFFFFFF:
    break;
  }
  return (uintptr_t)f;
}

uintptr_t reschedule_handler(uintptr_t saved_esp) {
  return dispatch(saved_esp, false, false);
}

uintptr_t irq0_handler(uintptr_t saved_esp) {
  ++ticks;
  return dispatch(saved_esp, true, false);
}

uintptr_t irq1_handler(uintptr_t saved_esp) {
  keyboard_handle_irq();
  return saved_esp;
}

uintptr_t block_intr_handler(uintptr_t saved_esp) {
  return dispatch(saved_esp, false, true);
}
