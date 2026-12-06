// SDK calls the game makes that PsyZ does not build yet. Each is either implemented here
// from its documented behaviour or logs once and does nothing (marked "stub"); the
// backlog in docs/status.md lists the stubs.
#include <cstdint>
#include <cstdio>

extern "C" {
// PsyZ's libsnd internals (PsyQ decomp, libsnd_private.h).
void _SsSndPause(short access, short seq);
void _SsSndReplay(short access, short seq);
}

namespace {

void LogOnce(bool& done, const char* what) {
    if (done) return;
    done = true;
    std::fprintf(stderr, "bof3: %s is a stub in the port\n", what);
}

struct Matrix {  // PsyQ MATRIX: 3.12 fixed-point rotation, then translation
    std::int16_t m[3][3];
    std::int32_t t[3];
};
static_assert(sizeof(Matrix) == 32);

struct SVector {
    std::int16_t vx, vy, vz, pad;
};

}  // namespace

extern "C" {

// PsyQ's __main runs C++ static constructors; the game has none.
void __main(void) {}

// SYS_StartLogo runs the logo player executable (LOGO/*.EXE) through Exec. The logo is a
// separate image; until it builds as a module, the port skips it and returns as Exec
// does when the program ends.
long Exec(void* /*exec*/, long /*argc*/, char** /*argv*/) {
    static bool logged;
    LogOnce(logged, "Exec (the logo movie is skipped)");
    return 1;
}

// m1 = m0 * m1 (rotation part, 3.12 fixed point); libgte MulMatrix2.
Matrix* MulMatrix2(Matrix* m0, Matrix* m1) {
    Matrix r = *m1;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            std::int32_t sum = 0;
            for (int k = 0; k < 3; ++k) sum += m0->m[i][k] * m1->m[k][j];
            r.m[i][j] = static_cast<std::int16_t>(sum >> 12);
        }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m1->m[i][j] = r.m[i][j];
    return m1;
}

// v1 = m * v0 (3.12 fixed point); libgte ApplyMatrixSV.
SVector* ApplyMatrixSV(Matrix* m, SVector* v0, SVector* v1) {
    std::int32_t in[3] = {v0->vx, v0->vy, v0->vz};
    std::int16_t out[3];
    for (int i = 0; i < 3; ++i)
        out[i] = static_cast<std::int16_t>((m->m[i][0] * in[0] + m->m[i][1] * in[1] + m->m[i][2] * in[2]) >> 12);
    v1->vx = out[0];
    v1->vy = out[1];
    v1->vz = out[2];
    return v1;
}

// SEP variants of the sequence calls: libsnd forwards them to the per-sequence internals.
void SsSepPause(short access, short seq) { _SsSndPause(access, seq); }
void SsSepReplay(short access, short seq) { _SsSndReplay(access, seq); }

void SsSepSetDecrescendo(short, short, short, long) {
    static bool logged;
    LogOnce(logged, "SsSepSetDecrescendo");
}

void SsSetRVol(short, short) {
    static bool logged;
    LogOnce(logged, "SsSetRVol");
}

void SeAutoVol(short, short, short, short) {
    static bool logged;
    LogOnce(logged, "SeAutoVol");
}

}  // extern "C"
