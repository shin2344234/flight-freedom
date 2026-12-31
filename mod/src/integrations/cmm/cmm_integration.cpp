#include "integrations/cmm/cmm_integration.h"

// Runtime detection of CrimsonModMenu.asi determines whether the integration
// activates: when the host is not found or negotiation fails, every entry
// point is a no-op and the mod runs standalone.

#include <Windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Uses the C++ SDK header: crimson::v1::LoadApi handles GetProcAddress,
// version validation and struct-size checks internally, and crimson::Value
// builds setting values.
#include <crimson_mod_menu.hpp>

#include "core/log.h"
#include "core/paths.h"
#include "version.h"

namespace
{
    // Unique mod ID inside the host.
    constexpr char kModId[] = "flight_freedom";

    // Tab key and section key, mirroring the [settings] section of FlightFreedom.ini.
    constexpr char kTabKey[] = "settings";
    constexpr char kSectionKey[] = "settings";
    constexpr char kResearchSectionKey[] = "research";
    constexpr wchar_t kIniSection[] = L"settings";

    // Host module name, detected at runtime; when absent the mod stays standalone.
    constexpr wchar_t kHostModule[] = L"CrimsonModMenu.asi";

    // Same keys and defaults as ReadSettings in mod.cpp, all kept as floats:
    // boolean keys are converted to 0/1 at the control boundary, matching how
    // the ini is read (_wtof != 0).
    struct SettingsState
    {
        float ceiling;
        float noFlyZones;
        float abyssSummon;
        float platformSummon;
        float blockedSummon;
        float roofSummon;
        float townFlight;
        float hideMapNoFly;
        float blackstarStays;
        float blackstarCooldown;
        float skystreakerCooldown;
        float probe;
        float aboveCeiling;
        float summonAnywhere;
        float groundCheck;
        float landedTimeout;
    };

    // Static description of one setting: the key is the ini key name, plus the
    // control type and value range.
    struct ItemDef
    {
        const char* key;
        const char* title;
        const char* description;
        bool        isBool;
        float       def;
        float       minV;
        float       maxV;
        float       step;
        bool        isInteger;
        bool        readOnly;
        size_t      offset;
    };

    // Covers all 16 keys of the [settings] section, in the order of
    // data/FlightFreedom.inimeta. LandedTimeout is retired and ignored by the
    // mod, so it is shown as a read-only control; [sites], [patch] and [watch]
    // are free-form research sections with user-defined keys and no fixed key
    // set to map to controls.
    const ItemDef kItems[] = {
        { "Ceiling", "Flying ceiling",
          "0 keeps the game's own ceiling, -1 removes it, any other number sets that height. Read once at startup.",
          false, -1.0f, -1.0f, 100000.0f, 1.0f, false, false, offsetof(SettingsState, ceiling) },
        { "NoFlyZones", "Ignore region no-fly lists",
          "On, no region blocks any mount: no dismount at height and no refused ride into a listed region.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, noFlyZones) },
        { "AbyssSummon", "Ignore the Abyss summon region refusal",
          "The summon validator never refuses for the region, so summoning in the Abyss still works with NoFlyZones off.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, abyssSummon) },
        { "PlatformSummon", "Ignore the underfoot summon refusal",
          "Does nothing on the current game (the check was removed in 2.04.00); kept so an older ini still reads.",
          true, 0.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, platformSummon) },
        { "BlockedSummon", "Ignore the something-in-the-way summon refusal",
          "On, a summon is never refused because something solid is close around you.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, blockedSummon) },
        { "RoofSummon", "Ignore the roof and indoor summon refusal",
          "On, a summon is never refused for a roof or a ceiling overhead.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, roofSummon) },
        { "TownFlight", "Ignore the town dismount",
          "On, flying low over a town off the road never dismounts you.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, townFlight) },
        { "HideMapNoFly", "Hide the red towns on the world map",
          "On, the world map paints no town red while you ride Blackstar or a war machine. Changes only what the map draws.",
          true, 0.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, hideMapNoFly) },
        { "BlackstarStays", "Keep Blackstar from flying off",
          "On, Blackstar stays where you leave him instead of lifting off about 30 seconds after landing.",
          true, 1.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, blackstarStays) },
        { "BlackstarCooldown", "Blackstar summon cooldown (seconds)",
          "0 removes it, -1 leaves the table alone, any other number is that many seconds. The game's own is 3600.",
          false, 0.0f, -1.0f, 100000.0f, 1.0f, true, false, offsetof(SettingsState, blackstarCooldown) },
        { "SkystreakerCooldown", "Skystreaker summon cooldown (seconds)",
          "-1 leaves the table alone, 0 removes it, any other number is that many seconds. The game's own is 9000.",
          false, -1.0f, -1.0f, 100000.0f, 1.0f, true, false, offsetof(SettingsState, skystreakerCooldown) },
        { "Probe", "Research mode",
          "Hooks every mount-related condition and grows the log large. Not needed for the mod to work.",
          true, 0.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, probe) },
        { "AboveCeiling", "Research: allow above a height",
          "Only with Probe on: a region refusal at or above this height is answered allowed. 0 off, -1 any height.",
          false, 0.0f, -1.0f, 100000.0f, 1.0f, false, false, offsetof(SettingsState, aboveCeiling) },
        { "SummonAnywhere", "Research: allow any summon gate",
          "Only with Probe on: a refusing summon gate is answered allowed. Not a fix for anything.",
          true, 0.0f, 0.0f, 0.0f, 0.0f, false, false, offsetof(SettingsState, summonAnywhere) },
        { "GroundCheck", "Research: ground-check distance",
          "Only with Probe on: overrides the vehicleinfo ground-check distance (the game's own is 30). 0 leaves the game's value alone.",
          false, 0.0f, 0.0f, 1000.0f, 1.0f, false, false, offsetof(SettingsState, groundCheck) },
        { "LandedTimeout", "Retired: old Blackstar timer (ignored)",
          "Retired and ignored by the mod; shown read-only so an old ini value stays visible. BlackstarStays replaces it.",
          true, 0.0f, 0.0f, 0.0f, 0.0f, false, true, offsetof(SettingsState, landedTimeout) },
    };

    constexpr uint32_t kItemCount = static_cast<uint32_t>(sizeof(kItems) / sizeof(kItems[0]));

    // The first 11 items form the main section; the rest go into the collapsible
    // research section, mirroring the advanced flags in the inimeta.
    constexpr uint32_t kMainItemCount = 11;

    // Returns the float slot in the state that the item description points at.
    float& Slot(SettingsState& s, const ItemDef& d)
    {
        return *reinterpret_cast<float*>(reinterpret_cast<char*>(&s) + d.offset);
    }

    const float& Slot(const SettingsState& s, const ItemDef& d)
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<const char*>(&s) + d.offset);
    }

    // Defaults are derived from kItems so a single edit propagates everywhere.
    SettingsState DefaultsFromItems()
    {
        SettingsState s{};
        for (const ItemDef& d : kItems)
            Slot(s, d) = d.def;
        return s;
    }

    const SettingsState& Defaults()
    {
        static const SettingsState d = DefaultsFromItems();
        return d;
    }

    const ItemDef* FindItem(const char* key)
    {
        if (!key) return nullptr;
        for (const ItemDef& d : kItems)
            if (std::strcmp(d.key, key) == 0) return &d;
        return nullptr;
    }

    // ASCII-only widening; key names and formatted values stay inside ASCII.
    void Widen(const char* src, wchar_t* dst, size_t cap)
    {
        size_t i = 0;
        for (; src[i] && i + 1 < cap; ++i)
            dst[i] = static_cast<unsigned char>(src[i]);
        dst[i] = L'\0';
    }

    // Same read as ReadSetting in mod.cpp: FlightFreedom.ini next to the plugin,
    // [settings] section, missing keys fall back to the compiled-in defaults.
    float ReadIniFloat(const wchar_t* key, const wchar_t* fallback)
    {
        const std::wstring ini = fp::Paths::File(FP_INI);
        wchar_t buf[64] = {};
        GetPrivateProfileStringW(kIniSection, key, fallback, buf, 64, ini.c_str());
        return static_cast<float>(_wtof(buf));
    }

    // Validates a value coming from the host; mistyped, non-finite or
    // out-of-range values are ignored.
    bool AcceptValue(const ItemDef& d, const CrimsonSettingValue& v, float& out)
    {
        if (d.isBool)
        {
            if (v.type != CRIMSON_VALUE_BOOL || v.bool_val > 1) return false;
            out = v.bool_val ? 1.0f : 0.0f;
            return true;
        }
        float f = 0.0f;
        if (v.type == CRIMSON_VALUE_FLOAT) f = v.float_val;
        else if (v.type == CRIMSON_VALUE_INT) f = static_cast<float>(v.int_val);
        else return false;
        if (!std::isfinite(f) || f < d.minV || f > d.maxV) return false;
        out = f;
        return true;
    }

    // All state lives in static storage and is never freed; the host deep-copies
    // all strings and structs before a callback returns, so callbacks may build
    // their answers on the stack.
    CRITICAL_SECTION          g_lock;
    // Host module handle, kept after successful negotiation; API pointers are
    // only valid while the host stays loaded.
    crimson::v1::ModHostSession g_session;
    SettingsState             g_working{};
    SettingsState             g_saved{};

    struct PendingWrite
    {
        std::string key;
        float       value;
        bool        isBool;
    };

    // O
    // Save queue and background writer: on_save_config only copies and enqueues,
    // so no disk I/O happens on the host render thread.
    std::vector<PendingWrite> g_pending;
    HANDLE                    g_saveEvent = nullptr;
    HANDLE                    g_saveThread = nullptr;

    struct Lock
    {
        Lock()  { EnterCriticalSection(&g_lock); }
        ~Lock() { LeaveCriticalSection(&g_lock); }
    };

    int GetModInfo(const char*, CrimsonModInfo* out, void*)
    {
        try
        {
            if (!out) return 0;
            out->mod_name = "Flight Freedom";
            out->mod_description =
                "Lifts the flying ceiling, the region no-fly list and the summon refusals, keeps Blackstar "
                "from flying off on his own and can remove his summon cooldown. Every setting is read once "
                "at startup, so a change needs a restart.";
            return 1;
        }
        catch (...) { return 0; }
    }

    int GetHomepage(const char*, CrimsonModHomepage* out, void*)
    {
        try
        {
            if (!out) return 0;
            out->title   = "Flight Freedom";
            out->summary = "Lifts the flying ceiling and the no-fly zones of Crimson Desert.";
            out->author  = "Seth";
            out->version = FP_VERSION;
            out->url     = "https://www.nexusmods.com/crimsondesert/mods/3488";
            return 1;
        }
        catch (...) { return 0; }
    }

    int GetTabs(const char*, CrimsonModTabList* out, void*)
    {
        try
        {
            if (!out) return 0;
            static const CrimsonModTabDescriptor kTabs[] = { { kTabKey, "Settings" } };
            out->tabs = kTabs;
            out->tab_count = 1;
            return 1;
        }
        catch (...) { return 0; }
    }

    int GetTabContent(const char* tabKey, const char*, CrimsonModTabContent* out, void*)
    {
        try
        {
            if (!out || !tabKey || std::strcmp(tabKey, kTabKey) != 0) return 0;

            SettingsState snapshot;
            {
                Lock lock;
                snapshot = g_working;
            }

            // The host deep-copies before the callback returns, so stack storage is fine.
            CrimsonModSettingItem items[kItemCount];
            for (uint32_t i = 0; i < kItemCount; ++i)
            {
                const ItemDef& d = kItems[i];
                CrimsonModSettingItem& it = items[i];
                it = {};
                it.key = d.key;
                it.title = d.title;
                it.description = d.description;
                it.control_type = d.isBool ? CRIMSON_CONTROL_TOGGLE : CRIMSON_CONTROL_NUMBER;
                // Read-only items only display their current value and take no edits.
                it.read_only = static_cast<uint8_t>(d.readOnly ? 1 : 0);
                if (d.isBool)
                {
                    // crimson::Value(bool) builds a CRIMSON_VALUE_BOOL (stored as 0/1).
                    it.default_value = crimson::Value(d.def != 0.0f);
                    it.current_value = crimson::Value(Slot(snapshot, d) != 0.0f);
                }
                else
                {
                    // crimson::Value(float) builds a CRIMSON_VALUE_FLOAT.
                    it.default_value = crimson::Value(d.def);
                    it.current_value = crimson::Value(Slot(snapshot, d));
                    it.constraints.min_value = d.minV;
                    it.constraints.max_value = d.maxV;
                    it.constraints.step = d.step;
                    it.constraints.is_integer = static_cast<uint8_t>(d.isInteger ? 1 : 0);
                }
                // Every setting is read once at startup, so the host shows a
                // restart notice after saving; read-only items never change and
                // need no restart notice.
                it.requires_restart = static_cast<uint8_t>(d.readOnly ? 0 : 1);
            }

            // Two sections: the main settings, and a collapsible research
            // section that starts collapsed.
            CrimsonModSection sections[2];
            sections[0] = {};
            sections[0].key = kSectionKey;
            sections[0].title = "Flight Freedom";
            sections[0].items = &items[0];
            sections[0].item_count = kMainItemCount;
            sections[1] = {};
            sections[1].key = kResearchSectionKey;
            sections[1].title = "Research";
            sections[1].items = &items[kMainItemCount];
            sections[1].item_count = kItemCount - kMainItemCount;
            sections[1].collapsible = 1;
            sections[1].default_collapsed = 1;
            out->sections = sections;
            out->section_count = 2;
            return 1;
        }
        catch (...) { return 0; }
    }

    void OnSettingChanged(const char* tabKey, const char* itemKey, const CrimsonSettingValue* value, void*)
    {
        try
        {
            if (!value || !tabKey || std::strcmp(tabKey, kTabKey) != 0) return;
            const ItemDef* d = FindItem(itemKey);
            // Read-only items accept no changes.
            if (!d || d->readOnly) return;
            float v = 0.0f;
            if (!AcceptValue(*d, *value, v)) return;
            Lock lock;
            Slot(g_working, *d) = v;
        }
        catch (...) {}
    }

    void ResetDefaults(const char* tabKey, void*)
    {
        try
        {
            // A null tabKey means all tabs; this mod has only one.
            if (tabKey && std::strcmp(tabKey, kTabKey) != 0) return;
            Lock lock;
            g_working = Defaults();
            // Read-only items are excluded from reset and keep their values.
            for (const ItemDef& d : kItems)
                if (d.readOnly)
                    Slot(g_working, d) = Slot(g_saved, d);
        }
        catch (...) {}
    }

    void OnSaveConfig(const CrimsonModConfigEntry* entries, uint32_t count, void*)
    {
        try
        {
            if (!entries || !count) return;
            bool any = false;
            {
                Lock lock;
                for (uint32_t i = 0; i < count; ++i)
                {
                    const CrimsonModConfigEntry& e = entries[i];
                    if (!e.tab_key || std::strcmp(e.tab_key, kTabKey) != 0) continue;
                    const ItemDef* d = FindItem(e.item_key);
                    // Read-only items are never written back to the ini.
                    if (!d || d->readOnly) continue;
                    float v = 0.0f;
                    if (!AcceptValue(*d, e.value, v)) continue;
                    // Borrowed strings and values are copied into owned storage
                    // before returning; partial tab snapshots are merged into the
                    // complete state.
                    Slot(g_working, *d) = v;
                    Slot(g_saved, *d) = v;
                    g_pending.push_back({ d->key, v, d->isBool });
                    any = true;
                }
            }
            // Disk writes are dispatched to the background worker so the render
            // thread performs no file I/O.
            if (any && g_saveEvent) SetEvent(g_saveEvent);
        }
        catch (...) {}
    }

    int OnDiscard(const char* const*, uint32_t, void*)
    {
        try
        {
            // Restores only from the in-memory saved snapshot: no file I/O and
            // no waiting on other threads here.
            Lock lock;
            g_working = g_saved;
            return 1;
        }
        catch (...) { return 0; }
    }

    // Background save worker: writes queued key values back to FlightFreedom.ini
    // next to the plugin. WritePrivateProfileStringW edits the file in place,
    // preserving comments, unmapped keys and encoding, which is exactly what
    // the mod owned INI pattern requires.
    DWORD WINAPI SaveWorker(LPVOID)
    {
        const std::wstring ini = fp::Paths::File(FP_INI);
        for (;;)
        {
            WaitForSingleObject(g_saveEvent, INFINITE);
            for (;;)
            {
                std::vector<PendingWrite> batch;
                {
                    Lock lock;
                    if (g_pending.empty()) break;
                    batch.swap(g_pending);
                }
                for (const PendingWrite& w : batch)
                {
                    char val[32];
                    if (w.isBool)
                        snprintf(val, sizeof val, "%d", w.value != 0.0f ? 1 : 0);
                    else
                        snprintf(val, sizeof val, "%g", static_cast<double>(w.value));
                    wchar_t wkey[64], wval[32];
                    Widen(w.key.c_str(), wkey, 64);
                    Widen(val, wval, 32);
                    if (!WritePrivateProfileStringW(kIniSection, wkey, wval, ini.c_str()))
                        LOG_ERR("[cmm] could not write %s=%s to the ini (error %lu); the menu value stays unapplied.",
                            w.key.c_str(), val, GetLastError());
                }
            }
        }
        return 0;
    }
}

namespace fp::cmm
{
    void Initialize()
    {
        try
        {
            InitializeCriticalSection(&g_lock);

            // Load and validate the existing ini before connecting to the host;
            // missing keys fall back to the same compiled-in defaults ReadSettings uses.
            {
                SettingsState loaded = Defaults();
                for (const ItemDef& d : kItems)
                {
                    char fb[32];
                    snprintf(fb, sizeof fb, "%g", static_cast<double>(d.def));
                    wchar_t wfb[32], wkey[64];
                    Widen(fb, wfb, 32);
                    Widen(d.key, wkey, 64);
                    Slot(loaded, d) = ReadIniFloat(wkey, wfb);
                }
                Lock lock;
                g_working = loaded;
                g_saved = loaded;
            }

            if (!GetModuleHandleW(kHostModule))
            {
                LOG("[cmm] CrimsonModMenu.asi is not loaded; running standalone with no menu integration.");
                return;
            }

            g_saveEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!g_saveEvent)
            {
                LOG_ERR("[cmm] could not create the save event (error %lu); running standalone.", GetLastError());
                return;
            }
            g_saveThread = CreateThread(nullptr, 0, SaveWorker, nullptr, 0, nullptr);
            if (!g_saveThread)
            {
                LOG_ERR("[cmm] could not start the save worker (error %lu); running standalone.", GetLastError());
                return;
            }

            CrimsonModRegistration reg{};
            reg.abi_version = CRIMSON_MOD_SETTINGS_ABI_VERSION;
            reg.struct_size = sizeof(reg);
            reg.mod_id = kModId;
            reg.fallback_name = "Flight Freedom";
            reg.mod_version = FP_VERSION;
            reg.mod_author = "Seth";
            reg.has_homepage = 1;
            reg.user_data = nullptr;
            reg.get_mod_info = &GetModInfo;
            reg.get_tabs = &GetTabs;
            reg.get_tab_content = &GetTabContent;
            reg.get_homepage = &GetHomepage;
            reg.on_setting_changed = &OnSettingChanged;
            reg.reset_defaults = &ResetDefaults;
            reg.on_save_config = &OnSaveConfig;

            if (!g_session.Register(reg))
            {
                LOG_ERR("[cmm] Crimson Mod Menu registration failed; running standalone.");
                return;
            }

            if (CRIMSON_API_HAS(g_session.Api(), set_discard_callback))
                g_session.Api().set_discard_callback(kModId, &OnDiscard, nullptr);

            const std::wstring ini = fp::Paths::File(FP_INI);
            LOG_OK("[cmm] registered with Crimson Mod Menu as %s (%s %s by Seth). Settings save back to %ls and need a restart to apply.",
                kModId, FP_NAME, FP_VERSION, ini.c_str());
        }
        catch (...)
        {
            LOG_ERR("[cmm] integration failed with an exception; running standalone.");
        }
    }

    void Shutdown(bool processExiting)
    {
        g_session.Unregister(processExiting);
        if (g_saveThread)
        {
            SetEvent(g_saveEvent);
            WaitForSingleObject(g_saveThread, 1500);
            CloseHandle(g_saveThread);
            g_saveThread = nullptr;
        }
        if (g_saveEvent)
        {
            CloseHandle(g_saveEvent);
            g_saveEvent = nullptr;
        }
    }
}
