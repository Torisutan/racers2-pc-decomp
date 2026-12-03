// Un-anchored TU placeholder (docs/ai/naming.md scheme): the .cpp containing OG FUN_004132c0 is not
// yet identified. Role is unambiguous (ASCII -> UTF16 widen into a short[] buffer + trailing int field
// @+0x20), so a low-risk descriptive class name cWideText is kept per the naming exception. Backend sp5.
//
// NEAR-MATCH FLOOR (control-flow 100%, reg-alloc only, invariant across all 5 backends): OG does
// `mov eax,ecx` to free ecx for the widened-char temp (cx/cl), needing only esi callee-saved; MSVC
// from this C keeps `this` in ecx and burns an extra callee-saved reg (ebx) for the char temp.
// LEVER (banked from this fn): an OG `ret N` larger than the arg count reveals an unused trailing arg.

struct cWideText {
    short buf[16];   // +0x00
    int   field;     // +0x20
    void Init(const char *src, int val);
};

// OG FUN_004132c0, 56B, __thiscall
void cWideText::Init(const char *src, int val)
{
    if (src) {
        short *d = buf;
        char c;
        do {
            *d = (short)*src;
            c = *src;
            src++;
            d++;
        } while (c != '\0');
        field = val;
        return;
    }
    buf[0] = 0;
    field = val;
}
