#include "interrupts.h"
#include "scheduling.h"
#include "threading.h"
#include "utils.h"
#include <stddef.h>

#ifdef RR_SCHEDULING
#include "rr_priority_scheduling.h"
#endif

__attribute__((aligned(0x10))) static idt_entry_t idt[256];
static idtr_t idtr;
static uintptr_t idle_esp;

__attribute__((noreturn)) void exception_handler(void);
void exception_handler() { _halt_routine(); }
extern const uintptr_t isr_stub_table[32];
extern void irq0_stub(void);
extern void reschedule_stub(void);

static uint64_t ticks = 0;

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
  uintptr_t reschedule_stub_addr = (uintptr_t)&reschedule_stub;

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

  idtr.base = (uint32_t)(uintptr_t)&idt[0];
  idtr.limit = sizeof(idt) - 1;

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

#ifdef RMS_SCHEDULING

uintptr_t reschedule_handler_rms(uintptr_t saved_esp) {
  Thread *curr = get_curr_running_thread();
  if (curr != NULL) {
    if (curr->args->metadata.period == 0)
      curr->status = TERMINATED;

    else
      curr->status = WAITING;

    curr->remaining_budget = 0;
  }
  if (curr == NULL)
    idle_esp = saved_esp;
  else
    curr->stack_pointer = saved_esp;

  Thread *to_be_run = schedule(ticks);

  if (curr != NULL && curr->status == TERMINATED)
    curr->status = FREE;

  if (to_be_run != NULL) {
    return to_be_run->stack_pointer;
  } else
    return idle_esp;
}

uintptr_t irq0_rms_handler(uintptr_t saved_esp) {
  ticks++;
  Thread *curr = get_curr_running_thread();

  if (curr != NULL && curr->status == RUNNING) {
    if (curr->remaining_budget > 0)
      curr->remaining_budget--;

    if (curr->remaining_budget == 0) {
      if (curr->args->metadata.period == 0)
        curr->status = TERMINATED;

      else
        curr->status = EXPIRED;
    }
  }

  if (curr == NULL)
    idle_esp = saved_esp;
  else
    curr->stack_pointer = saved_esp;

  Thread *to_be_run = schedule(ticks);

  if (curr != NULL && curr->status == TERMINATED)
    curr->status = FREE;

  if (to_be_run != NULL) {
    return to_be_run->stack_pointer;
  } else
    return idle_esp;
}
#endif

#ifdef RR_SCHEDULING
uintptr_t irq0_rr_handler(uintptr_t saved_esp) {
  ticks++;
  Thread *curr = get_curr_running_thread();

  if (curr != NULL && curr->status == RUNNING) {
    if (curr->remaining_budget > 0)
      curr->remaining_budget--;
  }
  if (curr == NULL)
    idle_esp = saved_esp;
  else
    curr->stack_pointer = saved_esp;

  Thread *to_be_run = schedule(ticks);

  if (curr != NULL && curr->status == TERMINATED)
    curr->status = FREE;
  if (to_be_run != NULL) {
    return to_be_run->stack_pointer;
  } else
    return idle_esp;
}

uintptr_t reschedule_handler_rr(uintptr_t saved_esp) {
  Thread *curr = get_curr_running_thread();
  if (curr != NULL) {
    curr->status = TERMINATED;
    curr->remaining_budget = 0;
  }

  if (curr == NULL)
    idle_esp = saved_esp;
  else
    curr->stack_pointer = saved_esp;

  Thread *to_be_run = schedule(ticks);

  if (curr != NULL && curr->status == TERMINATED)
    curr->status = FREE;

  if (to_be_run != NULL) {
    return to_be_run->stack_pointer;
  } else
    return idle_esp;
}
#endif

/*
 * Our handler for reschedule events.
 *
 * Fired when we complete a task before its sheduled deadline.
 *
 * In these cases if it's a one-time task we mark as terminated.
 *
 * Otherwise we mark as WAITING.
 *
 * Run `schedule()` so that we can switch to
 * next task if eligible
 * */
uintptr_t reschedule_handler(uintptr_t saved_esp) {
#ifdef RMS_SCHEDULING
  return reschedule_handler_rms(saved_esp);
#endif

#ifdef RR_SCHEDULING
  return reschedule_handler_rr(saved_esp);
#endif
}

// Called when we have a timer interrupt triggered
uintptr_t irq0_handler(uintptr_t saved_esp) {
#ifdef RMS_SCHEDULING
  return irq0_rms_handler(saved_esp);
#endif

#ifdef RR_SCHEDULING
  return irq0_rr_handler(saved_esp);
#endif
}
