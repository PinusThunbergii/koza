.syntax unified
.thumb
.section .vectors,"a",%progbits
.word _stack_top, reset_handler
.rept 14
.word fault_handler
.endr

.section .text.start,"ax",%progbits
.global reset_handler
.thumb_func
reset_handler:
    ldr r0, =_zero_begin
    ldr r1, =_zero_end
    movs r2, #0
1:  cmp r0, r1
    bhs 2f
    str r2, [r0], #4
    b 1b
2:  bl main
.thumb_func
fault_handler:
    b fault_handler
