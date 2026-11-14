#include "idt.h"

__attribute__((aligned(0x10))) static idt_entry_t idt[256];
static idtr_t idtr;

__attribute__((noreturn)) void exception_handler(void);
void exception_handler() { _halt_routine(); }
