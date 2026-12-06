#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include <stdint.h>

/** An 8-byte gate descriptor in the i386 interrupt descriptor table.
 *
 *
 * Fields:
 *
 * `isr_low`: lower 16 bits of handler offset
 *
 * `kernel_cs`: code segment selector loaded into cs
 *
 * `reserved`: must be 0
 *
 * `attributes`: present bit, privilege level and gate type
 *
 * `isr_high`: high 16 bits of the handler offset
 * */
typedef struct IdtEntry {
  uint16_t isr_low;   ///< Low 16 bits of the handler offset.
  uint16_t kernel_cs; ///< Code segment selector loaded into CS.
  uint8_t reserved;   ///< Must be zero.
  uint8_t attributes; ///< Present bit, privilege level, and gate type.
  uint16_t isr_high;  ///< High 16 bits of the handler offset.
} __attribute__((packed)) idt_entry_t;

typedef struct {
  uint16_t limit;
  uint32_t base;
} __attribute__((packed)) idtr_t;

_Noreturn void _halt_routine(void);
void _load_idt(const idtr_t *descriptor);
void idt_init(void);
void _setup_pic(void);
void init_pit(void);
uintptr_t irq0_handler(uintptr_t saved_esp);
uint64_t get_ticks();

#endif
