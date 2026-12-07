/* Forced first into every game unit (-include). Redefines address macros the host cannot
 * honour as spelled; each is listed for the decomp lanes in docs/status.md. */
#ifndef BOF3_PORT_H
#define BOF3_PORT_H

#include <psx/mem.h>

/* The kernel block sits at physical 0x100, inside the host's unmappable first 64 KB; the
 * PS1 mirrors it at KSEG0 0x80000100, which the port maps. */
#undef KERNEL_RAM
#define KERNEL_RAM(offset) MEM_PTR(u8, 0x80000100u + (u32)(offset))

/* The game finished loading an EMI archive (emi.c, EMI_UpdateStream): the port installs the
 * program images now in RAM. match.h leaves the hook empty unless it is predefined. */
void Port_EmiArchiveLoaded(void);
#define PORT_EMI_ARCHIVE_LOADED() Port_EmiArchiveLoaded()

#endif
