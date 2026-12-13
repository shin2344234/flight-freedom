// Exercises fp::sites outside the game: hooks four functions in this very
// executable through the ini, calls them, and checks that arguments, return
// values, overrides, patches and watches all behave. Run it after any change
// to sites.cpp or farhook.cpp; a thunk that is wrong by one byte would
// otherwise cost a game session to discover.
#include <Windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/paths.h"
#include "game/mem.h"
#include "game/signatures.h"
#include "game/sites.h"
#include "game/tables.h"
#include "version.h"

// Optimisation off so the prologues spill their arguments: five-byte stores
// with no rip-relative operand, which is what farhook can steal.
#pragma optimize("", off)
__declspec(noinline) uint64_t Plain(uint64_t a, double f, uint64_t c, uint64_t d, uint64_t e, uint64_t g)
{
    volatile uint64_t s = a + c + d + e + g + static_cast<uint64_t>(f);
    if (a > 0) s += Plain(a - 1, f, c, d, e, g);   // nesting through the hook
    return s;
}
__declspec(noinline) uint64_t Forced(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    volatile uint64_t s = a * 3 + b + c + d;
    return s;
}
__declspec(noinline) uint64_t Skipped(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    volatile uint64_t s = a + b + c + d;
    return s + 1000;
}
__declspec(noinline) uint64_t WritesOut(uint32_t* out, uint64_t b, uint64_t c, uint64_t d)
{
    volatile uint64_t s = b + c + d;
    *out = 0x1234;
    return s;
}
__declspec(noinline) uint64_t ArgSwap(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    volatile uint64_t s = a + b * 2 + c + d;
    return s;
}
__declspec(noinline) uint64_t Throwing(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    volatile uint64_t s = a + b + c + d;
    if (s) throw std::runtime_error("through the hook");
    return s;
}
#pragma optimize("", on)

static volatile uint8_t g_patchable[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

// A function whose prologue is `sub rsp,28h; call Helper; add rsp,28h; ret`,
// built in an executable page within 2 GB of Helper so the call can be a
// rel32. farhook has to relocate that call into the trampoline; several of
// the game's functions start this way.
__declspec(noinline) uint64_t Helper() { return 42; }
static uint8_t* g_relocated = nullptr;
static uint8_t* MakeRelocated()
{
    const uintptr_t anchor = reinterpret_cast<uintptr_t>(&Helper);
    uint8_t* page = nullptr;
    for (uintptr_t hint = (anchor & ~0xFFFFull) + 0x100000; hint < anchor + 0x40000000 && !page; hint += 0x100000)
        page = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(hint), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return nullptr;
    uint8_t* p = page;
    *p++ = 0x48; *p++ = 0x83; *p++ = 0xEC; *p++ = 0x28;             // sub rsp, 0x28
    *p++ = 0xE8;                                                    // call rel32
    const int32_t rel = static_cast<int32_t>(anchor - reinterpret_cast<uintptr_t>(p + 4));
    memcpy(p, &rel, 4); p += 4;
    *p++ = 0x48; *p++ = 0x83; *p++ = 0xC4; *p++ = 0x28;             // add rsp, 0x28
    *p++ = 0xC3;                                                    // ret
    FlushInstructionCache(GetCurrentProcess(), page, 16);
    return page;
}
static volatile uint32_t g_watched = 0x11223344;

// Code for ResolvePatch to search for, in an executable section of this image:
// one sequence that is there once, and one that is there twice. g_notCode has
// a third, in a section that cannot run.
#pragma section(".fptest", read, execute)
__declspec(allocate(".fptest")) extern const volatile uint8_t g_code[] = {
    0xCC, 0xCC, 0xE8, 0x10, 0x20, 0x30, 0x40, 0x74, 0x7D, 0x5A, 0xC3, 0x91, 0x17, 0xCC,
    0xE9, 0x01, 0x74, 0x35, 0xA7, 0x3B, 0xD6, 0x62, 0xCC,
    0xE9, 0x02, 0x74, 0x35, 0xA7, 0x3B, 0xD6, 0x62, 0xCC };
extern const volatile uint8_t g_notCode[] = { 0x74, 0x44, 0x9E, 0x2D, 0xB8, 0x71, 0x0C, 0xF3 };
static uint8_t* g_builtinTarget = nullptr;

// A fake table loader planted in this executable's own image, so the walk from
// a failure message back to the read that names the field can be run without
// the game. Both buffers are ordinary statics, which puts them in the module
// the scanner searches. The field name is never written as one literal: the
// scan looks for it by bytes, and a second copy anywhere in the image would
// make it ambiguous on purpose.
static char g_fakeMsgOk[96];
static char g_fakeMsgTwo[96];
static char g_fakeMsgThree[96];
static char g_fakeMsgFour[96];
static char g_fakeMsgFive[96];
static char g_fakeMsgSix[96];
static uint8_t g_fakeLoader[320];
// The two reader thunks a loader can call: the 8-byte one the walk wants, and
// a 4-byte one it has to turn down.
static uint8_t g_fakeThunk8[16];
static uint8_t g_fakeThunk4[16];

static void BuildFieldName(char* out, size_t n)
{
    strcpy_s(out, n, "_callMercenary");
    strcat_s(out, n, "TestField");
}

// mov rax,[rcx]; mov r8d,size; jmp [rax+0x28]
static void EmitThunk(uint8_t* p, uint8_t size)
{
    const uint8_t bytes[] = { 0x48, 0x8B, 0x01, 0x41, 0xB8, size, 0x00, 0x00, 0x00, 0x48, 0xFF, 0x60, 0x28 };
    memcpy(p, bytes, sizeof bytes);
}

static void PutCall(uint8_t* at, const uint8_t* target)
{
    at[0] = 0xE8;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<intptr_t>(target) - reinterpret_cast<intptr_t>(at + 5));
    memcpy(at + 1, &rel, 4);
}

// lea rdx,[rsi+off]; mov rcx,rdi; call reader; test al,al; jne;
// xor edx,edx; lea rcx,[rbp+0x20]; call (the error), as 2.04.00 has it
static size_t EmitRead(uint8_t* p, uint32_t off, const uint8_t* reader)
{
    const uint8_t bytes[] = { 0x48, 0x8D, 0x96, 0, 0, 0, 0, 0x48, 0x8B, 0xCF, 0xE8, 0, 0, 0, 0,
                              0x84, 0xC0, 0x75, 0x17, 0x33, 0xD2, 0x48, 0x8D, 0x4D, 0x20, 0xE8, 0, 0, 0, 0 };
    memcpy(p, bytes, sizeof bytes);
    memcpy(p + 3, &off, 4);
    PutCall(p + 10, reader);
    PutCall(p + 25, reader);
    return sizeof bytes;
}

// The inline 4-byte read 2.05.00's vehicleinfo loader has:
// lea rdx,[rsi+off]; mov rax,[rdi]; mov r8d,4; mov rcx,rdi; call [rax+0x28];
// test al,al; jne. disp8 when `wide` is false, disp32 when it is true.
static size_t EmitRead4(uint8_t* p, uint32_t off, bool wide)
{
    size_t n = 0;
    p[n++] = 0x48; p[n++] = 0x8D;
    if (wide) { p[n++] = 0x96; memcpy(p + n, &off, 4); n += 4; }
    else      { p[n++] = 0x56; p[n++] = static_cast<uint8_t>(off); }
    const uint8_t rest[] = { 0x48, 0x8B, 0x07, 0x41, 0xB8, 0x04, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xCF,
                             0xFF, 0x50, 0x28, 0x84, 0xC0, 0x75, 0x0C };
    memcpy(p + n, rest, sizeof rest);
    return n + sizeof rest;
}

// lea rcx,[rip+msg]
static size_t EmitMsgLea(uint8_t* p, const char* msg)
{
    p[0] = 0x48; p[1] = 0x8D; p[2] = 0x0D;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<intptr_t>(msg) - reinterpret_cast<intptr_t>(p + 7));
    memcpy(p + 3, &rel, 4);
    return 7;
}

static int g_fail = 0;
static void Check(bool ok, const char* what)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

static void Touch(const wchar_t* name)
{
    if (FILE* f = _wfopen(fp::Paths::File(name).c_str(), L"wb")) fclose(f);
}

static bool Exists(const wchar_t* name)
{
    return GetFileAttributesW(fp::Paths::File(name).c_str()) != INVALID_FILE_ATTRIBUTES;
}

static int CountLines(const char* needle)
{
    std::vector<std::string> lines;
    fp::Log::Snapshot(lines, 400);
    int n = 0;
    for (const auto& l : lines) if (l.find(needle) != std::string::npos) ++n;
    return n;
}

int main()
{
    fp::Paths::Init(GetModuleHandleW(nullptr));
    fp::Log::Claim(L"SitesTest");
    const uintptr_t base = fp::mem::Game().base;
    auto rva = [&](const void* p) { return reinterpret_cast<uintptr_t>(p) - base; };

    g_relocated = MakeRelocated();
    Check(g_relocated != nullptr, "built a function with a call in its prologue");
    using Fn = uint64_t (*)();
    Check(g_relocated && reinterpret_cast<Fn>(g_relocated)() == 42, "that function works before hooking");

    char ini[1024];
    snprintf(ini, sizeof ini,
        "[sites]\r\n"
        "reloc = 0x%llX, lines=5, stack=1\r\n"
        "plain = 0x%llX, dump=1, lines=20, stack=4\r\n"
        "forced = 0x%llX, ret=0x2A, after=1\r\n"
        "skipped = 0x%llX, skip=0x77\r\n"
        "throwing = 0x%llX, leave=0\r\n"
        "writesout = 0x%llX, out=1\r\n"
        "argswap = 0x%llX, a2=0x100, after=1\r\n"
        "[patch]\r\n"
        "p = 0x%llX : 5A 5B\r\n"
        "[watch]\r\n"
        "w = 0x%llX, 4\r\n",
        static_cast<unsigned long long>(rva(g_relocated)),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&Plain))),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&Forced))),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&Skipped))),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&Throwing))),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&WritesOut))),
        static_cast<unsigned long long>(rva(reinterpret_cast<const void*>(&ArgSwap))),
        static_cast<unsigned long long>(rva(const_cast<const uint8_t*>(g_patchable))),
        static_cast<unsigned long long>(rva(const_cast<const uint32_t*>(&g_watched))));
    {
        FILE* f = _wfopen(fp::Paths::File(FP_INI).c_str(), L"wb");
        if (!f) { printf("cannot write the ini\n"); return 2; }
        fputs(ini, f);
        fclose(f);
    }

    const bool installed = fp::sites::Install(true);
    Check(installed, "sites installed");
    Check(CountLines("hooked at") == 7, "seven sites hooked");
    Check(ArgSwap(1, 2, 3, 4) == 1 + 4 + 3 + 4, "a2= with after=1 leaves the first call alone");
    Check(ArgSwap(1, 2, 3, 4) == 1 + 0x200 + 3 + 4, "a2= replaced rdx on the second call");
    Check(CountLines("argument 2 replaced") == 1, "argument replacement logged once");
    {
        uint32_t o = 0;
        WritesOut(&o, 1, 2, 3);
        Check(o == 0x1234, "WritesOut still writes through its out-pointer");
        Check(CountLines("out arg1 -> u32 4660") == 1, "out= logged the value written through arg1");
    }
    Check(g_relocated && reinterpret_cast<Fn>(g_relocated)() == 42, "relocated call rel32 still reaches Helper through the trampoline");
    Check(CountLines("reloc call 1 returned 0x2A") == 1, "relocated site logged its return");
    Check(g_patchable[0] == 0x5A && g_patchable[1] == 0x5B && g_patchable[2] == 3, "patch applied to two bytes");
    {
        static volatile uint8_t target[4] = { 0x74, 0x75, 0x90, 0x90 };
        const uint8_t orig[2] = { 0x74, 0x75 }, repl[2] = { 0xEB, 0x75 }, wrong[2] = { 0x11, 0x22 };
        const uintptr_t r = rva(const_cast<const uint8_t*>(target));
        Check(!fp::sites::ApplyPatch("builtin", r, wrong, repl, 2) && target[0] == 0x74, "built-in patch refuses when the original bytes differ");
        Check(!fp::sites::ApplyPatch("builtin", r, orig, repl, 2, "74 75 CC") && target[0] == 0x74, "built-in patch refuses when the code around it differs");
        Check(CountLines("the code around it is not what") == 1, "the context refusal was logged");
        Check(fp::sites::ApplyPatch("builtin", r, orig, repl, 2, "74 75 ?? 90") && target[0] == 0xEB && target[1] == 0x75, "built-in patch writes when the original bytes and the code around them match");
        Check(fp::sites::ApplyPatch("builtin", r, orig, repl, 2) && CountLines("already reads") == 1, "built-in patch is a no-op when already applied");
        Check(CountLines("not the bytes this build should have") == 1, "the refusal was logged");
        g_builtinTarget = const_cast<uint8_t*>(target);
    }
    {
        const uint8_t je[2] = { 0x74, 0x7D }, jmp[2] = { 0xEB, 0x7D };
        const uint8_t je2[2] = { 0x74, 0x35 }, jmp2[2] = { 0xEB, 0x35 };
        const uint8_t je3[2] = { 0x74, 0x44 }, jmp3[2] = { 0xEB, 0x44 };
        const uintptr_t code = rva(const_cast<const uint8_t*>(g_code)), other = rva(reinterpret_cast<const void*>(&Helper));
        const char* once = "E8 ?? ?? ?? ?? 74 7D 5A C3 91 17";

        fp::sig::BytePatch p = { "moved", other, je, jmp, 2, once, 5, other + 1 };
        Check(fp::sites::ResolvePatch(p) == code + 7, "a patch at none of its addresses is found by its context");
        Check(CountLines("moved: the code is at none") == 1, "the search was logged with the address");
        Check(fp::sites::ApplyPatch(p.name, fp::sites::ResolvePatch(p), p.orig, p.repl, p.len, p.ctx, p.ctxBack) &&
              g_code[7] == 0xEB && g_code[8] == 0x7D, "the found site is patched");
        Check(fp::sites::ResolvePatch(p) == other, "a site that no longer has its original bytes is not found again");

        p = { "known", other, je2, jmp2, 2, "E9 02 74 35 A7 3B D6 62", 2, other + 1, other + 2, code + 25 };
        Check(fp::sites::ResolvePatch(p) == code + 25 && CountLines("known: ") == 0, "a listed address is used without a search");

        p = { "twice", other, je2, jmp2, 2, "E9 ?? 74 35 A7 3B D6 62", 2 };
        Check(fp::sites::ResolvePatch(p) == other && CountLines("twice: the code is at none") == 1, "two matches are refused");
        Check(!fp::sites::ApplyPatch(p.name, other, p.orig, p.repl, p.len, p.ctx, p.ctxBack) && g_code[16] == 0x74 &&
              g_code[25] == 0x74, "and nothing is written at either");

        p = { "data", other, je3, jmp3, 2, "74 44 9E 2D B8 71 0C F3", 0 };
        Check(g_notCode[0] == 0x74 && fp::sites::ResolvePatch(p) == other &&
              CountLines("data: a search of the game found one match") == 1, "a match outside code is refused");
    }
    Check(CountLines("[watch] w at") == 1, "watch logged once at install");

    const uint64_t p = Plain(2, 1.5, 3, 4, 5, 6);
    // 2+3+4+5+6+1 = 21, then 1+...=20, then 0+...=19 -> 60
    Check(p == 60, "Plain returned the right value through nested hooks");
    Check(CountLines("plain call 1 from") == 1 && CountLines("plain call 3 from") == 1, "three nested entries logged");
    Check(CountLines("plain call 3 returned") == 1 && CountLines("plain call 1 returned") == 1, "nested returns logged in order");
    Check(CountLines("1.5d") >= 1, "double argument in xmm1 logged");
    Check(CountLines("not executable memory") == 0 && CountLines("no RVA in") == 0, "no bogus entries from the ini");
    // main's call site (+0x1AEF or wherever it lands) must be the first frame,
    // and the walk must reach the CRT before leaving the image.
    Check(CountLines("[site]     +0x") >= 6, "unwind walked real frames inside the image");
    Check(CountLines("a5=0x5 a6=0x6") >= 1, "stack arguments read");
    Check(CountLines("unwind from the caller") >= 1, "caller unwind ran");

    const uint64_t f0 = Forced(1, 2, 3, 4);
    Check(f0 == 12, "ret= with after=1 leaves the first call alone");
    const uint64_t f = Forced(1, 2, 3, 4);
    Check(f == 0x2A, "ret= replaced the second call's return value");
    Check(CountLines("return value replaced with") == 1, "override logged once");

    const uint64_t s = Skipped(1, 2, 3, 4);
    Check(s == 0x77, "skip= returned without running the function");
    Check(CountLines("skipped: returning") == 1, "skip logged");

    bool caught = false;
    try { Throwing(1, 2, 3, 4); }
    catch (const std::runtime_error&) { caught = true; }
    Check(caught, "exception propagated through a leave=0 site");

    g_watched = 0x55667788;
    fp::sites::Tick();
    Check(CountLines("(changed)") == 1, "watch noticed the change");
    fp::sites::Summarise();
    Check(CountLines("plain          3 calls") == 1, "summary counted three plain calls");

    fp::sites::Remove();
    Check(g_patchable[0] == 1 && g_patchable[1] == 2, "patch restored on remove");
    Check(g_builtinTarget && g_builtinTarget[0] == 0x74 && g_builtinTarget[1] == 0x75, "built-in patch restored on remove");

    // RemovePerProcessLogs deletes files, so it is checked against decoys
    // instead of trusted. Everything here is written next to this exe, which
    // is the folder Paths::Init pointed at.
    {
        const wchar_t* doomed[] = {
            L"FFTest.other-1.log", L"FFTest.other-99999.log", L"FFTest.other-x.log",
        };
        const wchar_t* spared[] = {
            L"FFTest.log", L"FFTest.01.log", L"FFTest.other.log",
            L"FFTest.other-1.txt", L"FFTestXother-1.log", L"Other.log",
        };
        for (const wchar_t* n : doomed) Touch(n);
        for (const wchar_t* n : spared) Touch(n);

        const int gone = fp::Log::RemovePerProcessLogs(L"FFTest");
        Check(gone == 3, "removed exactly the three per-process logs");
        for (const wchar_t* n : doomed) Check(!Exists(n), "per-process log deleted");
        for (const wchar_t* n : spared) Check(Exists(n), "neighbour left alone");
        Check(fp::Log::RemovePerProcessLogs(L"FFTest") == 0, "a second pass finds nothing");

        for (const wchar_t* n : spared) DeleteFileW(fp::Paths::File(n).c_str());
    }

    // LoaderFieldOffset reads the offset out of the loader's code instead of
    // out of the table's values, which is what makes it survive a mod that
    // edits the table's data file. The walk is the part worth testing: the
    // message is found first and the read is behind it, with whatever the
    // compiler left in the gap.
    {
        char field[64];
        BuildFieldName(field, sizeof field);
        snprintf(g_fakeMsgOk, sizeof g_fakeMsgOk, "TestInfo of %s could not be read.", field);
        snprintf(g_fakeMsgTwo, sizeof g_fakeMsgTwo, "TestInfo of %sB could not be read.", field);
        snprintf(g_fakeMsgThree, sizeof g_fakeMsgThree, "TestInfo of %sC could not be read.", field);
        EmitThunk(g_fakeThunk8, 8);
        EmitThunk(g_fakeThunk4, 4);

        uint8_t* p = g_fakeLoader;
        p += EmitRead(p, 0x160, g_fakeThunk8);
        EmitMsgLea(p, g_fakeMsgOk);
        Check(fp::tables::LoaderFieldOffset("TestInfo", field) == 0x160, "the read in front of the message names the offset");

        // The same shape through the reader for a 4-byte field: whatever the
        // offset is, it is not an 8-byte field's.
        uint8_t* q = g_fakeLoader + 48;
        EmitMsgLea(q + EmitRead(q, 0x158, g_fakeThunk4), g_fakeMsgTwo);
        char fieldB[64];
        snprintf(fieldB, sizeof fieldB, "%sB", field);
        Check(fp::tables::LoaderFieldOffset("TestInfo", fieldB) == -1, "a read through another reader is refused");
        Check(CountLines("other than the 8-byte reader") >= 1, "the refusal said why");

        // Something between the read and the message load means the read is
        // not this message's.
        uint8_t* r = g_fakeLoader + 96;
        const size_t n = EmitRead(r, 0x168, g_fakeThunk8);
        r[n] = 0x90;
        EmitMsgLea(r + n + 1, g_fakeMsgThree);
        char fieldC[64];
        snprintf(fieldC, sizeof fieldC, "%sC", field);
        Check(fp::tables::LoaderFieldOffset("TestInfo", fieldC) == -1, "a read that does not end at the message is refused");
        Check(CountLines("no field read in front of it") >= 1, "that refusal said why");

        Check(fp::tables::LoaderFieldOffset("TestInfo", "_noSuchFieldAnywhere") == -1, "a field with no message is refused");

        // The 4-byte walk names the ceiling. Both lea encodings, and the
        // 8-byte walk has to refuse the same code, and the other way round.
        snprintf(g_fakeMsgFour, sizeof g_fakeMsgFour, "TestInfo of %sD could not be read.", field);
        snprintf(g_fakeMsgFive, sizeof g_fakeMsgFive, "TestInfo of %sE could not be read.", field);
        snprintf(g_fakeMsgSix, sizeof g_fakeMsgSix, "TestInfo of %sF could not be read.", field);
        char fieldD[64], fieldE[64], fieldF[64];
        snprintf(fieldD, sizeof fieldD, "%sD", field);
        snprintf(fieldE, sizeof fieldE, "%sE", field);
        snprintf(fieldF, sizeof fieldF, "%sF", field);
        uint8_t* s4 = g_fakeLoader + 160;
        EmitMsgLea(s4 + EmitRead4(s4, 0x3C, false), g_fakeMsgFour);
        Check(fp::tables::LoaderF32Offset("TestInfo", fieldD) == 0x3C, "the inline 4-byte read names the offset, disp8");
        Check(fp::tables::LoaderFieldOffset("TestInfo", fieldD) == -1, "the 8-byte walk refuses a 4-byte read");
        uint8_t* s5 = g_fakeLoader + 208;
        EmitMsgLea(s5 + EmitRead4(s5, 0x19C, true), g_fakeMsgFive);
        Check(fp::tables::LoaderF32Offset("TestInfo", fieldE) == 0x19C, "the inline 4-byte read names the offset, disp32");
        Check(fp::tables::LoaderF32Offset("TestInfo", field) == -1, "the 4-byte walk refuses an 8-byte read");
        Check(CountLines("no 4-byte field read in front of it") >= 1, "that refusal said why");
        uint8_t* s6 = g_fakeLoader + 256;
        const size_t n6 = EmitRead4(s6, 0x40, false);
        s6[n6] = 0x90;
        EmitMsgLea(s6 + n6 + 1, g_fakeMsgSix);
        Check(fp::tables::LoaderF32Offset("TestInfo", fieldF) == -1, "a 4-byte read that does not end at the message is refused");
    }

    // PickSpawnDuration decides where Blackstar's spawn duration lives from a
    // copy of two records, so it can be asked here about records that no game
    // would produce. The cases that matter are the ones another mod makes: the
    // summon cooldowns are somebody else's field and 1.1.5 required them, so
    // zeroing them has to leave the answer alone.
    {
        struct Row
        {
            uint8_t b[0x200] = {};
            void Put(unsigned off, int64_t v) { memcpy(b + off, &v, sizeof v); }
        };
        const unsigned cool = fp::sig::kOff_Char_CallCoolTime, dur = fp::sig::kOff_Char_SpawnDuration, decoy = 0x40;
        auto pick = [&](const Row& s, const Row& w) {
            return fp::tables::PickSpawnDuration(s.b, w.b, sizeof s.b);
        };

        {   // the game as it ships
            Row s, w;
            s.Put(cool, 3600); s.Put(dur, 600);
            w.Put(cool, 300);  w.Put(dur, 0);
            const auto p = pick(s, w);
            Check(p.off == (int)dur && p.candidates == 1 && !p.already, "stock records give the loader's offset");

            Row s2 = s, w2 = w;                       // a cooldown mod got there first
            s2.Put(cool, 0); w2.Put(cool, 0);
            Check(pick(s2, w2).off == (int)dur, "zeroed cooldowns do not take the duration away");
        }
        {   // a second offset carrying the same pair, settled by the cooldowns
            Row s, w;
            s.Put(cool, 3600); s.Put(dur, 600); s.Put(decoy, 600);
            w.Put(cool, 300);  w.Put(dur, 0);
            const auto p = pick(s, w);
            Check(p.candidates == 2 && p.off == (int)dur, "the cooldowns break a tie between two offsets");

            s.Put(cool, 0); w.Put(cool, 0);           // and with those gone, the loader's offset does
            Check(pick(s, w).off == (int)dur, "the loader's offset breaks the tie the cooldowns cannot");

            s.Put(dur, 0); s.Put(0x188, 600); w.Put(0x188, 0);
            Check(pick(s, w).off == -1, "two offsets and no way to choose writes nothing");
        }
        {   // already at 0, and nothing to go on at all
            Row s, w;
            s.Put(cool, 3600); w.Put(cool, 300);
            const auto p = pick(s, w);
            Check(p.off == (int)dur && p.already, "a duration already at 0 is recognised, not rewritten");
            Row z1, z2;
            Check(pick(z1, z2).off == -1, "empty records write nothing");
        }
    }

    // Once the writer runs, a line is queued and the writer puts it in the
    // file. Up to 1.1.19 the writer never wrote anything and Write flushed on
    // the caller's thread, so this checks that queued lines do reach disk,
    // in order, info within the flush interval and an error at once.
    {
        auto onDisk = [](const char* needle) -> long
        {
            FILE* f = _wfopen(fp::Paths::File(L"SitesTest.log").c_str(), L"rb");
            if (!f) return -1;
            std::string all;
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) all.append(buf, n);
            fclose(f);
            const size_t at = all.find(needle);
            return at == std::string::npos ? -1 : static_cast<long>(at);
        };
        auto waitFor = [&](const char* needle) -> long
        {
            for (int i = 0; i < 100; ++i)
            {
                const long at = onDisk(needle);
                if (at >= 0) return at;
                Sleep(10);
            }
            return -1;
        };
        fp::Log::StartWriter();
        LOG("[test] queued info line one");
        LOG("[test] queued info line two");
        LOG_ERR("[test] queued error line");
        const long e = waitFor("queued error line");
        const long one = waitFor("queued info line one");
        const long two = waitFor("queued info line two");
        Check(one >= 0 && two >= 0, "lines logged after StartWriter reach the file");
        Check(e >= 0, "an error line logged after StartWriter reaches the file");
        Check(one >= 0 && two > one && e > two, "the writer keeps them in the order they were logged");
    }

    std::vector<std::string> lines;
    fp::Log::Snapshot(lines, 400);
    printf("\n--- log ---\n");
    for (const auto& l : lines) printf("%s\n", l.c_str());
    printf("\n%s\n", g_fail ? "FAILED" : "ALL PASSED");
    fp::Log::Shutdown();
    return g_fail ? 1 : 0;
}
