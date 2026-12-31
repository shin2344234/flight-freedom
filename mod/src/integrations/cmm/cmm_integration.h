#pragma once

// Optional Crimson Mod Menu integration entry point for Flight Freedom.
//
// The integration detects the host CrimsonModMenu.asi at runtime; when it is
// absent or negotiation fails this module is a no-op and the mod runs
// standalone.
//
// All implementation lives in cmm_integration.cpp next to this header.

namespace fp::cmm
{
    // Called at the end of fp::Mod::Initialize, outside the loader lock and after
    // Paths::Init. Reads FlightFreedom.ini and registers the mod through the C API
    // when the host is present; any failure falls back to standalone mode. Never
    // throws and never affects the mod itself.
    void Initialize();
    void Shutdown(bool processExiting = false);
}
