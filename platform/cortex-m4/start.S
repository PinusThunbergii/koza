.syntax unified
.thumb
.section .vectors,"a",%progbits
.word _stack_top, reset_handler
.rept 13
.word fault_handler
.endr
.word systick_handler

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
2:  ldr r0, =0x12345678
    ldr r3, =0x20006001
    blx r3
    ldr r1, =0x597B0C39
    cmp r0, r1
    bne fault_handler
    bl main
.thumb_func
fault_handler:
    ldr r0, =0x20008000
    ldr r1, =0xBAD00001
    str r1, [r0]
    b .

.section .probe,"ax",%progbits
.incbin "probe.bin"
