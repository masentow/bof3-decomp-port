/* PsyQ 3.7 libsnd.h declares the sequencer callbacks the game installs in SsFCALL; PsyZ keeps them private. */
#ifndef BOF3_SHIM_LIBSND_H
#define BOF3_SHIM_LIBSND_H

#include_next <libsnd.h>

void _SsNoteOn(short, short, unsigned char, unsigned char);
void _SsSetProgramChange(short, short, unsigned char);
void _SsGetMetaEvent(short, short, unsigned char);
void _SsSetPitchBend(short, short);
void _SsSetControlChange(short, short, unsigned char);
void _SsContMainVol(short, short, unsigned char);
void _SsContPanpot(short, short, unsigned char);
void _SsContDamper(short, short, unsigned char);
void _SsContNrpn1(short, short, unsigned char);
void _SsContNrpn2(short, short, unsigned char);
void _SsContRpn1(short, short, unsigned char);
void _SsContRpn2(short, short, unsigned char);
void _SsContDataEntry(short, short, unsigned char);

#endif
