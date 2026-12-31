#include "core/mod.h"

#include <atomic>
#include <cstdio>
#include <cwchar>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <string>

#include "core/log.h"
#include "core/paths.h"
#include "integrations/cmm/cmm_integration.h"
#include "ini_default.h"
#include "game/conditions.h"
#include "game/mem.h"
#include "game/signatures.h"
#include "game/sites.h"
#include "game/tables.h"
#include "game/takeoff.h"
#include "game/cooldown.h"
#include "game/roof.h"
#include "version.h"

namespace
{
    std::atomic<bool> g_stop{false};
    HANDLE g_thread = nullptr;

    // The running exe's own file version, read from its version resource.
    // Players on other stores have builds the Steam numbers do not cover.
    void ExeVersion(char* out, size_t n)
    {
        snprintf(out, n, "unknown");
        const HMODULE exe = GetModuleHandleW(nullptr);
        const HRSRC res = FindResourceW(exe, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));  // RT_VERSION
        const HGLOBAL data = res ? LoadResource(exe, res) : nullptr;
        const auto* p = static_cast<const uint8_t*>(data ? LockResource(data) : nullptr);
        const DWORD size = res ? SizeofResource(exe, res) : 0;
        if (!p) return;
        for (DWORD i = 0; i + sizeof(VS_FIXEDFILEINFO) <= size; i += 4)
        {
            VS_FIXEDFILEINFO f;
            if (!fp::mem::ReadBytes(reinterpret_cast<uintptr_t>(p + i), &f, sizeof f)) return;
            if (f.dwSignature != 0xFEEF04BD) continue;
            snprintf(out, n, "%u.%u.%u.%u", HIWORD(f.dwFileVersionMS), LOWORD(f.dwFileVersionMS),
                     HIWORD(f.dwFileVersionLS), LOWORD(f.dwFileVersionLS));
            return;
        }
    }

    // FlightFreedom.ini next to the plugin, [settings] section.
    float ReadSetting(const wchar_t* key, const wchar_t* fallback)
    {
        const std::wstring ini = fp::Paths::File(FP_INI);
        wchar_t buf[64] = {};
        GetPrivateProfileStringW(L"settings", key, fallback, buf, 64, ini.c_str());
        return static_cast<float>(_wtof(buf));
    }

    // A DMM install is the plugin on its own, because the plugin is all DMM
    // registers, so there is no ini beside it and nothing for anybody to edit.
    // Every default is compiled in and the mod runs correctly without one,
    // which is exactly why the absence is confusing: ShawX99 was told to set
    // LandedTimeout in a file he had never been given. Write the documented ini
    // out when there is none there. An existing file is never touched, however
    // old or however empty.
    void WriteDefaultIni()
    {
        const std::wstring path = fp::Paths::File(FP_INI);
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;

        FILE* f = nullptr;
        const errno_t e = _wfopen_s(&f, path.c_str(), L"wb");
        if (e != 0 || !f)
        {
            LOG("[ini] %ls is not there and could not be written (errno %d). Every default is compiled "
                "in, so the mod still runs; there is just no file to change one in.", FP_INI, e);
            return;
        }
        const bool ok = fwrite(kDefaultIni, 1, kDefaultIniSize, f) == kDefaultIniSize;
        fclose(f);
        LOG(ok ? "[ini] no %ls beside the plugin, so one was written with every setting at its default "
                 "and a note on each. Edit it and restart the game."
               : "[ini] %ls was created but not written in full. Delete it and it will be written again.",
            FP_INI);
    }

    struct Settings
    {
        bool  probe;          // research hooks and the ini's [sites]/[patch]/[watch]
        float ceiling;        // 0 leave, -1 none, >0 that height
        bool  noFlyZones;     // region block list answers "not blocked"
        bool  abyssSummon;    // validator never refuses a summon for the region
        bool  platformSummon; // validator never refuses a summon for what is underfoot
        bool  blockedSummon;  // validator never refuses a summon for something in the way
        bool  roofSummon;     // validator never refuses a summon for a roof or a ceiling
        bool  townFlight;     // the town dismount condition can never be true
        bool  hideMapNoFly;   // the world map paints no town red while riding a flyer
        // Refuse the takeoff action a landed Blackstar's chart starts. Up to
        // 1.1.5 this wrote the spawn duration in characterinfo, which was
        // shown to do nothing; any number other than 0 now just means on.
        float blackstarStays;
        // Blackstar's summon cooldown in seconds; the game's is 3600. -1
        // leaves whatever the table holds, which may be another mod's value.
        float blackstarCooldown;
        // Skystreaker's summon cooldown in seconds, the same way; the game's is
        // 9000. -1, the default, leaves the table alone.
        float skystreakerCooldown;
        // Research only, Probe=1. 0 leaves the vehicleinfo 30.0 alone.
        float groundCheck;
        bool  oldLanded;      // an ini still setting the retired LandedTimeout
        float aboveCeiling;   // research only: height-based region override
        bool  summonAnywhere; // research only
    };

    Settings ReadSettings()
    {
        Settings s;
        s.probe          = ReadSetting(L"Probe", L"0") != 0.0f;
        s.ceiling        = ReadSetting(L"Ceiling", L"-1");
        s.noFlyZones     = ReadSetting(L"NoFlyZones", L"1") != 0.0f;
        s.abyssSummon    = ReadSetting(L"AbyssSummon", L"1") != 0.0f;
        s.platformSummon = ReadSetting(L"PlatformSummon", L"0") != 0.0f;
        s.blockedSummon  = ReadSetting(L"BlockedSummon", L"1") != 0.0f;
        s.roofSummon     = ReadSetting(L"RoofSummon", L"1") != 0.0f;
        s.townFlight     = ReadSetting(L"TownFlight", L"1") != 0.0f;
        s.hideMapNoFly   = ReadSetting(L"HideMapNoFly", L"0") != 0.0f;
        s.blackstarStays = ReadSetting(L"BlackstarStays", L"1");
        s.blackstarCooldown = ReadSetting(L"BlackstarCooldown", L"0");
        s.skystreakerCooldown = ReadSetting(L"SkystreakerCooldown", L"-1");
        s.groundCheck    = ReadSetting(L"GroundCheck", L"0");
        s.oldLanded      = ReadSetting(L"LandedTimeout", L"0") != 0.0f;
        s.aboveCeiling   = ReadSetting(L"AboveCeiling", L"0");
        s.summonAnywhere = ReadSetting(L"SummonAnywhere", L"0") != 0.0f;
        return s;
    }

    // Y only moves when the player does, so a line per tick would be noise.
    void SampleAltitude()
    {
        static float lastY[fp::conditions::kBodySlots];
        static bool  seen[fp::conditions::kBodySlots];
        for (int i = 0; i < fp::conditions::kBodySlots; ++i)
        {
            float p[3] = {};
            if (!fp::conditions::ReadBodyPos(i, p))
            {
                if (seen[i]) LOG("[pos] body %d stopped answering", i);
                seen[i] = false;
                continue;
            }
            if (seen[i] && fabsf(p[1] - lastY[i]) < 10.0f) continue;
            seen[i] = true;
            lastY[i] = p[1];
            LOG("[pos] body %d (%.1f, %.1f, %.1f) %s", i, p[0], p[1], p[2],
                fp::conditions::BodyClass(i));
        }
    }

    DWORD WINAPI Worker(LPVOID)
    {
        WriteDefaultIni();
        const Settings s = ReadSettings();

        LOG("[mod] %s %s for Crimson Desert 2.07.01 (exe 1.0.0.4014, also 3999, 3850 and 3840). Settings: Ceiling=%s NoFlyZones=%d "
            "AbyssSummon=%d PlatformSummon=%d BlockedSummon=%d RoofSummon=%d TownFlight=%d HideMapNoFly=%d BlackstarStays=%d BlackstarCooldown=%d SkystreakerCooldown=%d Probe=%d", FP_NAME,
            FP_VERSION, s.ceiling == 0.0f ? "0 (game's own)" : (s.ceiling < 0.0f ? "-1 (none)" : "custom"),
            s.noFlyZones ? 1 : 0, s.abyssSummon ? 1 : 0, s.platformSummon ? 1 : 0, s.blockedSummon ? 1 : 0, s.roofSummon ? 1 : 0,
            s.townFlight ? 1 : 0, s.hideMapNoFly ? 1 : 0,
            static_cast<int>(s.blackstarStays), static_cast<int>(s.blackstarCooldown),
            static_cast<int>(s.skystreakerCooldown), s.probe ? 1 : 0);
        if (s.oldLanded)
            LOG("[mod] LandedTimeout is set in the ini and is ignored. It never reached a timer: it wrote Blackstar's "
                "ground-check distance. BlackstarStays replaces it and is on unless set to 0.");
        char exeVersion[48];
        ExeVersion(exeVersion, sizeof exeVersion);
        LOG("[mod] game image at 0x%p, %zu bytes, exe version %s",
            reinterpret_cast<void*>(fp::mem::Game().base), fp::mem::Game().size, exeVersion);

        // The two byte patches. Each checks the original bytes first and says
        // so if they are not what this build carries.
        if (s.noFlyZones)
            fp::sites::ApplyPatch(fp::sig::kPatch_NoFlyZones.name, fp::sites::ResolvePatch(fp::sig::kPatch_NoFlyZones),
                                  fp::sig::kPatch_NoFlyZones.orig, fp::sig::kPatch_NoFlyZones.repl,
                                  fp::sig::kPatch_NoFlyZones.len, fp::sig::kPatch_NoFlyZones.ctx, fp::sig::kPatch_NoFlyZones.ctxBack);
        else
            LOG("[patch] NoFlyZones is 0: regions keep their block lists, so a flyer can still be dismounted "
                "where the game lists its mount, and a ride into such a region is still refused.");
        if (s.abyssSummon)
            fp::sites::ApplyPatch(fp::sig::kPatch_AbyssSummon.name, fp::sites::ResolvePatch(fp::sig::kPatch_AbyssSummon),
                                  fp::sig::kPatch_AbyssSummon.orig, fp::sig::kPatch_AbyssSummon.repl,
                                  fp::sig::kPatch_AbyssSummon.len, fp::sig::kPatch_AbyssSummon.ctx, fp::sig::kPatch_AbyssSummon.ctxBack);
        else
            LOG("[patch] AbyssSummon is 0: the summon validator keeps its region refusal.");
        // The underfoot check it patched is gone from 2.04.00, so the setting
        // is read only to say so.
        if (s.platformSummon)
            LOG("[patch] PlatformSummon is 1 and does nothing on this build: the game no longer refuses a summon "
                "because of what you are standing on, so there is nothing to patch.");
        if (s.blockedSummon)
            fp::sites::ApplyPatch(fp::sig::kPatch_BlockedSummon.name, fp::sites::ResolvePatch(fp::sig::kPatch_BlockedSummon),
                                  fp::sig::kPatch_BlockedSummon.orig, fp::sig::kPatch_BlockedSummon.repl,
                                  fp::sig::kPatch_BlockedSummon.len, fp::sig::kPatch_BlockedSummon.ctx, fp::sig::kPatch_BlockedSummon.ctxBack);
        else
            LOG("[patch] BlockedSummon is 0: a summon is still refused with \"You cannot do that here.\" when "
                "something solid is close around you, as on the Abyss Nexus.");
        bool roofPatched = false;
        const uintptr_t roofRva = fp::sites::ResolvePatch(fp::sig::kPatch_RoofSummon);
        if (s.roofSummon)
            roofPatched = fp::sites::ApplyPatch(fp::sig::kPatch_RoofSummon.name, roofRva,
                                  fp::sig::kPatch_RoofSummon.orig, fp::sig::kPatch_RoofSummon.repl,
                                  fp::sig::kPatch_RoofSummon.len, fp::sig::kPatch_RoofSummon.ctx, fp::sig::kPatch_RoofSummon.ctxBack);
        else
            LOG("[patch] RoofSummon is 0: a summon is still refused indoors, under a roof or on one. For the "
                "Wyvern the game says \"Cannot summon in this location.\"");
        // Either way, log what that check answers, so a refused summon says
        // in the log whether this is the check that refused it.
        fp::roof::Install(roofPatched, roofRva);
        if (s.townFlight)
            fp::sites::ApplyPatch(fp::sig::kPatch_TownFlight.name, fp::sites::ResolvePatch(fp::sig::kPatch_TownFlight),
                                  fp::sig::kPatch_TownFlight.orig, fp::sig::kPatch_TownFlight.repl,
                                  fp::sig::kPatch_TownFlight.len, fp::sig::kPatch_TownFlight.ctx, fp::sig::kPatch_TownFlight.ctxBack);
        else
            LOG("[patch] TownFlight is 0: flying low over a town off the road will dismount you, which is "
                "the game's own behaviour.");
        // Only what the world map draws. Nothing the game decides reads it.
        if (s.hideMapNoFly)
        {
            if (fp::sites::ApplyPatch(fp::sig::kPatch_HideMapNoFly.name, fp::sites::ResolvePatch(fp::sig::kPatch_HideMapNoFly),
                                      fp::sig::kPatch_HideMapNoFly.orig, fp::sig::kPatch_HideMapNoFly.repl,
                                      fp::sig::kPatch_HideMapNoFly.len, fp::sig::kPatch_HideMapNoFly.ctx,
                                      fp::sig::kPatch_HideMapNoFly.ctxBack))
                LOG("[map] HideMapNoFly is 1: the world map paints no town red while you ride Blackstar or a "
                    "war machine.");
        }
        else
            LOG("[map] HideMapNoFly is 0: the world map still paints towns red while you ride Blackstar or a "
                "war machine, as the game does.");

        if (s.blackstarStays != 0.0f)
        {
            if (s.blackstarStays != 1.0f)
                LOG("[blackstar] BlackstarStays is %g. Up to 1.1.5 a number here was a spawn duration, which turned "
                    "out to do nothing; any value other than 0 now means on.", s.blackstarStays);
            fp::takeoff::Install();
        }
        else
            LOG("[blackstar] BlackstarStays is 0, so Blackstar lifts off again about 30 seconds after he lands.");

        // Research mode: every condition hook, the ini's own hooks, the
        // height-based override and the summon-gate override. None of it is
        // needed for the mod to work; it is what found the two patches.
        if (s.probe)
        {
            LOG("[probe] Probe is 1: hooking the game's conditions and reading [sites], [patch] and [watch]. "
                "The log will be large.");
            fp::conditions::Install();
            fp::sites::Install(true);
            fp::conditions::SetSummonAnywhere(s.summonAnywhere);
            if (s.summonAnywhere)
                LOG("[override] SummonAnywhere is on. Note: with a mount already out this forces its ground check to "
                    "yes and produces \"Cannot summon mount while it's on the ground\"; it is not the Abyss fix.");
            fp::conditions::SetAboveCeiling(s.aboveCeiling);
            if (s.aboveCeiling < 0.0f)
                LOG("[override] AboveCeiling is -1: every region refusal is answered allowed.");
            else if (s.aboveCeiling > 0.0f)
                LOG("[override] AboveCeiling is %.1f: a region refusal at or above that is answered allowed. "
                    "NoFlyZones=1 already removes those refusals.", s.aboveCeiling);
        }
        else
        {
            fp::sites::Install(false);
            if (s.aboveCeiling != 0.0f || s.summonAnywhere)
                LOG("[mod] AboveCeiling and SummonAnywhere only apply with Probe=1 and are ignored.");
        }

        int waited = 0, tick = 0, coolTries = 0;
        bool reported = false;
        // One entry per mount whose summon cooldown has a setting. A negative
        // setting leaves that row alone and counts as done from the start.
        struct Cool
        {
            const char*             row;
            const char*             who;
            const char*             setting;
            fp::cooldown::MountId   id;
            float                   value;
            bool                    done;
            bool                    clearRunning;
        } cools[] = {
            { fp::sig::kCharBlackstarKey, "Blackstar", "BlackstarCooldown", fp::cooldown::kBlackstar,
              s.blackstarCooldown, s.blackstarCooldown < 0.0f, false },
            { fp::sig::kCharSkystreakerKey, "Skystreaker", "SkystreakerCooldown", fp::cooldown::kSkystreaker,
              s.skystreakerCooldown, s.skystreakerCooldown < 0.0f, false },
        };
        for (const Cool& c : cools)
            if (c.done)
                LOG("[cooldown] %s is negative, so %s's summon cooldown is left as the table has it.", c.setting,
                    c.who);
        // A cooldown already running keeps its end time whatever the table
        // says, so 0 also lets one of those through. Any other number is a
        // length the player chose, and a running cooldown is left to finish.
        // The hook is one for every mount and goes in once.
        bool wantHook = false;
        for (const Cool& c : cools) wantHook = wantHook || c.value == 0.0f;
        const bool hooked = wantHook && fp::cooldown::Install();
        for (Cool& c : cools) c.clearRunning = hooked && c.value == 0.0f;
        while (!g_stop.load())
        {
            // characterinfo is its own table and may land a poll or two after
            // the other two, so it is asked on each pass until it answers,
            // for two minutes at most.
            if (reported)
            {
                for (Cool& c : cools)
                {
                    if (c.done) continue;
                    uint16_t key = 0xFFFF;
                    const int r = fp::tables::SetMountCooldown(c.row, c.who, static_cast<int64_t>(c.value), &key);
                    if (r == fp::tables::kNotReady) continue;
                    c.done = true;
                    if (c.clearRunning && key != 0xFFFF) fp::cooldown::SetMountKey(c.id, key);
                }
                bool left = false;
                for (const Cool& c : cools) left = left || !c.done;
                if (left && ++coolTries == 60)   // a pass is 2 seconds
                {
                    for (Cool& c : cools)
                        if (!c.done)
                        {
                            LOG_ERR("[cooldown] characterinfo was still not loaded after two minutes, so %s keeps "
                                    "the game's summon cooldown this session.", c.who);
                            c.done = true;
                        }
                }
            }
            if (!reported)
            {
                reported = fp::tables::Probe();
                if (reported)
                {
                    if (s.probe && s.groundCheck != 0.0f)
                        fp::tables::SetGroundCheck(s.groundCheck);
                    if (s.ceiling == 0.0f)
                        LOG("[ceiling] Ceiling is 0, so the game's %.1f stands.", fp::sig::kVehicleFlyingCeiling);
                    else
                        fp::tables::SetFlyingCeiling(s.ceiling < 0 ? FLT_MAX : s.ceiling);
                }
                else if (++waited == 120)
                    LOG_ERR("[table] vehicleinfo and regioninfo were still not loaded after two minutes. The ceiling "
                            "will keep trying, but something about the resolver has changed on this build.");
            }
            if (s.probe)
            {
                SampleAltitude();
                if (++tick % 5 == 0) fp::conditions::DumpActors("periodic");
                fp::conditions::Summarise();
                fp::sites::Tick();
                fp::sites::Summarise();
                static long lastOv = 0;
                const long ov = fp::conditions::OverrideCount();
                if (ov != lastOv) { LOG("[override] %ld region refusals answered allowed so far", ov); lastOv = ov; }
                static long lastSv = 0;
                const long sv = fp::conditions::SummonOverrideCount();
                if (sv != lastSv) { LOG("[override] %ld summon gates answered allowed so far", sv); lastSv = sv; }
            }
            for (int i = 0; i < 20 && !g_stop.load(); ++i)
            {
                fp::takeoff::Drain();
                Sleep(100);
            }
        }
        LOG("[mod] worker stopped");
        return 0;
    }
}

namespace fp::Mod
{
    // The game is not the only process that loads this plugin. crashpad_handler.exe
    // does too, with a 671,744-byte image, which is its SizeOfImage on this build
    // and how it is recognised here. That instance names its own log, says why it
    // is doing nothing, and touches nothing.
    //
    // It is the only *executable* in bin64 that imports version.dll, and an
    // earlier version of this comment drew the wrong conclusion from that: that a
    // loader renamed to version.dll could only ever attach to the crash handler.
    // Ten DLLs in bin64 import version.dll as well, and one of them is
    // sentry.dll, which CrimsonDesert.exe imports statically on every launch. A
    // version.dll in bin64 is therefore loaded into the game too.
    static constexpr size_t kMinGameImage = 64ull * 1024 * 1024;

    void Initialize(HMODULE module)
    {
        Paths::Init(module);
        const size_t size = mem::Game().size;
        if (!mem::Game().base || size < kMinGameImage)
        {
            // One fixed name, not one per process id. crashpad_handler.exe
            // starts and exits repeatedly, and naming the file after the pid
            // left a new one behind every time with nothing to clear them.
            wchar_t name[96];
            _snwprintf_s(name, _countof(name), _TRUNCATE, L"%s.other", FP_FILEBASE);
            Log::ClaimSingle(name);

            wchar_t exe[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            const wchar_t* leaf = wcsrchr(exe, L'\\');
            LOG("[mod] %ls (pid %lu) has a %zu byte image, which is not the game, so nothing is changed "
                "here. The game's own log is %ls.log.", leaf ? leaf + 1 : exe,
                GetCurrentProcessId(), size, FP_FILEBASE);
            Log::Shutdown();
            return;
        }
        Log::Claim(FP_FILEBASE);
        if (const int gone = Log::RemovePerProcessLogs(FP_FILEBASE))
            LOG("[mod] removed %d stray %ls.other-<pid>.log files that builds up to 1.1.2 left in this "
                "folder. This build writes one %ls.other.log and replaces it.", gone, FP_FILEBASE, FP_FILEBASE);
        Log::StartWriter();
        g_thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        // Crimson Mod Menu integration entry point; a no-op when
        // CrimsonModMenu.asi is not loaded.
        fp::cmm::Initialize();
    }

    void Shutdown(bool processExiting)
    {
        fp::cmm::Shutdown(processExiting);
        g_stop.store(true);
        if (processExiting)
        {
            Log::Shutdown(true);
            return;
        }
        if (g_thread)
        {
            WaitForSingleObject(g_thread, 3000);
            CloseHandle(g_thread);
            g_thread = nullptr;
        }
        sites::Remove();
        conditions::Remove();
        Log::Shutdown();
    }
}
