// ScPhysics.cpp — scPhysics (PS2 oracle: scPhysics.cpp per LR2.MAP). PC cluster ~0x004f50xx, audited BY
// ADDRESS. An scPhysics record holds three leading scalars (@+0/+4/+8) followed by a 3x3 orientation matrix
// (@+0xc, row-major, 9 floats). Backend: base.

struct scPhysics {
    scPhysics();   // 0x004f50e0
};

// scPhysics::scPhysics()  (OG 0x004f50e0, 0x40 bytes; PS2 0x2292e0) — zero the three leading fields
// (@+0/+4/+8), then set the 3x3 matrix (@+0xc) to identity: diagonal = 1.0f (stored as the int 0x3f800000),
// off-diagonal = 0. Pure integer stores (no FP ops). Body-confirmed == PS2 scPhysics default ctor.
//
// REIMPLEMENTED (31/31, 96.8% skel, 100% CF; base=sp5=rtm, pack/pack5 worse). ONE instruction floors: the
// matrix index `base+j` emits `lea ebp,[edx+esi]` (SIB base = the inner counter j) vs the OG's `[esi+edx]`
// (SIB base = the outer induction `base`). Same effective address; backend-invariant 1-byte SIB canonicalization
// floor (operand-swap `j+base` does not flip it) — the ClearBrickManager floor class. Behaviorally exact.
scPhysics::scPhysics()
{
    int *p = (int *)this;
    unsigned i = 0;
    unsigned base = 0;
    p[0] = 0;
    p[1] = 0;
    p[2] = 0;
    do {
        unsigned j = 0;
        do {
            if (i == j)
                p[base + j + 3] = 0x3f800000;
            else
                p[base + j + 3] = 0;
            j++;
        } while (j < 3);
        base += 3;
        i++;
    } while (base < 9);
}
