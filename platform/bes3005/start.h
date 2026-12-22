#ifndef KOZA_BES3005_START_H
#define KOZA_BES3005_START_H
// Code that runs at the start and the end of a session goes into the start
// region, next to the entry and below the caller's stack (headset.lds), so
// that the main region keeps room for the rest. The linker script checks
// that the stack keeps MEM_STACK_MIN. A function without the mark that is
// inlined into a marked one goes with it.
#define KOZA_START __attribute__((section(".text.start")))
#endif
