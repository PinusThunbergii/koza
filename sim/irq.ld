ENTRY(reset)
SECTIONS {
    .vectors 0x20004000 : { *(.vectors) }
    .text : { *(.text*) }
    .call 0x20006000 : { *(.call) }
}
