/* PsyQ 3.7 kernel.h names the PS-X EXE header and pulls in r3000.h; PsyZ's has neither. */
#ifndef BOF3_SHIM_KERNEL_H
#define BOF3_SHIM_KERNEL_H

#include_next <kernel.h>

/* The PS-X EXE file header: "PS-X EXE", text and data, the EXEC block and the title. */
struct XF_HDR {
    char key[8];
    unsigned long text;
    unsigned long data;
    struct EXEC exec;
    char title[60];
};

/* R3000 cause register: the exception code bits. */
#ifndef CAUSE_EXCMASK
#define CAUSE_EXCMASK 0x0000003C
#endif

#endif
