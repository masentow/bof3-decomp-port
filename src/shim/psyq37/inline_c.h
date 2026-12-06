/* PsyQ 3.7 writes the inline GTE macros as MIPS assembly. The port runs the ones the game
 * uses on PsyZ's GTE through its register API. GTE data registers: 0-5 VXY0..VZ2,
 * 7 OTZ, 12-14 SXY0..SXY2, 19 SZ3. Commands: RTPS 0x0180001, RTPT 0x0280030. */
#ifndef BOF3_SHIM_INLINE_C_H
#define BOF3_SHIM_INLINE_C_H

#ifdef __cplusplus
extern "C" {
#endif
void Psyz_GteDataWrite(unsigned reg, unsigned int value);
unsigned int Psyz_GteDataRead(unsigned reg);
void Psyz_GteCommand(unsigned int cmd);
#ifdef __cplusplus
}
#endif

#define BOF3_GTE_WORD(p, i) (((const unsigned int*)(p))[i])

#define gte_ldv0(r0) \
    (Psyz_GteDataWrite(0, BOF3_GTE_WORD(r0, 0)), Psyz_GteDataWrite(1, BOF3_GTE_WORD(r0, 1)))
#define gte_ldv3c(r0)                                                                          \
    (Psyz_GteDataWrite(0, BOF3_GTE_WORD(r0, 0)), Psyz_GteDataWrite(1, BOF3_GTE_WORD(r0, 1)), \
     Psyz_GteDataWrite(2, BOF3_GTE_WORD(r0, 2)), Psyz_GteDataWrite(3, BOF3_GTE_WORD(r0, 3)), \
     Psyz_GteDataWrite(4, BOF3_GTE_WORD(r0, 4)), Psyz_GteDataWrite(5, BOF3_GTE_WORD(r0, 5)))
#define gte_rtps() Psyz_GteCommand(0x0180001)
#define gte_rtpt() Psyz_GteCommand(0x0280030)
#define gte_stsxy(r0)  (*(unsigned int*)(r0) = Psyz_GteDataRead(14))
#define gte_stsxy2(r0) (*(unsigned int*)(r0) = Psyz_GteDataRead(14))
#define gte_stsxy3(r0, r1, r2)                                                            \
    (*(unsigned int*)(r0) = Psyz_GteDataRead(12), *(unsigned int*)(r1) = Psyz_GteDataRead(13), \
     *(unsigned int*)(r2) = Psyz_GteDataRead(14))
#define gte_stszotz(r0) (*(int*)(r0) = (int)Psyz_GteDataRead(19) >> 2)

#endif
