/* PsyQ 3.7 asm.h names the MIPS registers as macros (r2, s0, ...) for assembly
 * sources, which collide with C member names on the host. kernel.h needs only
 * the saved-register count from it. */
#ifndef BOF3_SHIM_ASM_H
#define BOF3_SHIM_ASM_H

#define NREGS 40

#endif
