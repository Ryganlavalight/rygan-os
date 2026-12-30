// Both parts of the bootloader have this: the first 512 bytes, and what those load.

stop:
    hlt
    jmp stop

// Shows the text at si.
print:
    lodsb
    test %al, %al
    jz 1f
    call print_char
    jmp print
1:  ret

// Shows the character in al.
print_char:
    mov $0x0e, %ah
    mov $7, %bx  // in light grey
    int $0x10
    ret
