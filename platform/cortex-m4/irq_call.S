.syntax unified
.thumb
.section .entry,"ax",%progbits
.global irq_call
.thumb_func
irq_call:
    @ Require privileged thread mode on MSP. Never unmask a caller's interrupt.
    mrs r1, control
    ands r1, r1, #3
    mrs r2, ipsr
    orrs r1, r2
    mrs r2, primask
    orrs r1, r2
    mrs r2, basepri
    orrs r1, r2
    mrs r2, faultmask
    orrs r1, r2
    bne refused
    mov r2, sp
    ldr r3, =_call_top
    mov sp, r3
    push {r2, lr}
    bl irq_window
    pop {r2, lr}
    mov sp, r2
    bx lr
refused:
    movs r0, #1
    bx lr
.ltorg
