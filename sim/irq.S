.syntax unified
.thumb
.section .vectors,"a",%progbits
.word 0x2000c000, reset
.rept 254
.word fault
.endr
.text
.global reset
.thumb_func
reset:
    ldr r2, =0xe000e010
    movs r3, #0
    str r3, [r2]
    str r3, [r2, #4]
    str r3, [r2, #8]
    ldr r0, =0x20004000
    ldr r4, =0x20006001
    blx r4
    ldr r1, =0x20008000
    str r0, [r1]
    mov r2, sp
    str r2, [r1, #4]
    ldr r2, =0xe000ed08
    ldr r2, [r2]
    str r2, [r1, #8]
    ldr r2, =0xe000e010
    ldr r3, [r2]
    str r3, [r1, #20]
    ldr r3, [r2, #4]
    str r3, [r1, #24]
    ldr r3, [r2, #8]
    str r3, [r1, #28]
    @ Verify that a caller with interrupts masked is refused.
    cpsid i
    ldr r0, =0x20004000
    blx r4
    ldr r1, =0x20008000
    str r0, [r1, #12]
    mrs r0, primask
    str r0, [r1, #16]
1:  wfi
    b 1b
.thumb_func
fault:
    ldr r0, =0x20008000
    ldr r1, =0xbad00002
    str r1, [r0]
    b .
.section .call,"a",%progbits
.incbin CALL_IMAGE
