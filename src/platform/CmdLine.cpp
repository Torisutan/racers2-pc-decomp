// CmdLine.cpp -- PC-only command-line argument parsing (LR2, PC).
#include "WindowsInfo.h"
#include "CmdLine.h"
// Cluster 0x004b49e0-0x004b4b30, adjacent to the WindowUtil helpers (likely the same "PC/Windows
// Specific.cpp" platform .obj; grouped by concern here). No PS2 oracle -> descriptive LOCAL names +
// TODO owner. The process command line is cached at gWindowsInfo.commandLine. Backend base.

extern "C" char        *strncpy(char *dst, const char *src, unsigned int n);
extern "C" unsigned int  strlen(const char *s);
extern "C" void  StrLwr_0052e00a(char *s);            // FUN_0052e00a (in-place lower-case; CRT-ish)
extern "C" char *StrStr_0051adc0(const char *hay, const char *needle); // FUN_0051adc0 (substring)


// FUN_004b49e0 -- case-insensitive substring search: find `needle` in `haystack`, returning a pointer
// into the ORIGINAL haystack (the search itself runs on lower-cased 256-byte copies).
char *CmdLine_FindArg(char *haystack, char *needle)
{
    char a[256];
    char b[256];
    strncpy(a, haystack, 256);
    strncpy(b, needle, 256);
    StrLwr_0052e00a(a);
    StrLwr_0052e00a(b);
    char *hit = StrStr_0051adc0(a, b);
    if (hit == 0)
        return 0;
    return haystack + (hit - a);
}

// FUN_004b4a60 -- is `arg` present on the process command line?
int CmdLine_HasArg(char *arg)
{
    return CmdLine_FindArg(gWindowsInfo.commandLine, arg) != 0;
}

extern "C" int Atoi_0051a19b(const char *s);          // FUN_0051a19b (string->int; CRT atoi)

// FUN_004b4a80 -- read the value that follows `arg` on the command line into `out` (max outsize-1
// chars + NUL). Skips one leading space, honours a single pair of double-quotes (so a quoted value may
// contain spaces), and stops at the first unquoted space/quote or the end of the command line.
// FUNCTIONAL FLOOR (~60% skel / 76% CF, REIMPLEMENTED): behaviourally exact, but the two interleaved
// inline `strlen` intrinsics (repne scasb) + the quote/space parse loop create register pressure MSVC
// allocates differently from this source shape (ebx/edx/ecx roles + strlen-result arithmetic order).
// Not source-steerable without heavy contortion.
int CmdLine_GetArgValue(char *arg, char *out, int outsize)
{
    char *end = gWindowsInfo.commandLine + strlen(gWindowsInfo.commandLine);
    int i = 0;
    char *hit = CmdLine_FindArg(gWindowsInfo.commandLine, arg);
    if (hit == 0)
        return 0;
    char *v = hit + strlen(arg);
    if (v < end) {
        if (*v == ' ')
            v++;
        bool quoted = (*v == '"');
        if (quoted)
            v++;
        if (v < end) {
            while (i < outsize - 1) {
                char c = *v;
                if (c == '"')
                    quoted = !quoted;
                if (!quoted && (c == ' ' || c == '"'))
                    break;
                out[i] = c;
                i++;
                v++;
                if (end <= v)
                    break;
            }
        }
    }
    out[i] = 0;
    return 1;
}

// FUN_004b4b30 -- read `arg`'s value and parse the first run of digits in it as an integer.
// **TWO LOAD-BEARING SHAPES HERE — DO NOT "SIMPLIFY" EITHER (measured 24m, base):**
//  1. The digit test MUST be written `>= 0x30 && <= 0x39`, not `> 0x2f && < 0x3a`. VC6 preserves the
//     written constant, so the latter emits `cmp al,47`/`cmp al,58` against the OG's `cmp al,48`/`cmp al,57`.
//     Costs 10.4 skeleton / 12.5 CF.
//  2. The success path MUST be the `!= 0` if-body with `return 0;` as the tail, not an `== 0` early return.
//     The OG branches `jz`; the early-return form emits `jnz`. Costs a further 12.5 skeleton / 25.0 CF.
// Together: 51.7/CF 62.5 (both wrong) -> 74.6/CF 100.0 (both right).
// Residual is the scan-pointer register: the OG parks it in esi (with the matching `push esi`), VC6 uses
// ecx via `lea ecx,[esp]`. Not source-steerable.
int CmdLine_GetArgInt(char *arg)
{
    char buf[16];
    if (CmdLine_GetArgValue(arg, buf, 0x10) != 0) {
        unsigned char *p = (unsigned char *)buf;
        do {
            if (*p >= 0x30 && *p <= 0x39)
                break;
            p++;
        } while (p < (unsigned char *)&buf[15]);
        return Atoi_0051a19b((char *)p);
    }
    return 0;
}
