/*
 * Informational full-file SHA-256 reference values for identifying user-supplied PE files.
 * These are NOT an allowlist, signature check, or compatibility gate: unlisted files still load.
 */
#pragma once
#include <stddef.h>

typedef struct {
    const char *module_name;
    const char *label;
    const char *sha256;
} w64_known_game_sha256_t;

static const w64_known_game_sha256_t w64_known_game_sha256[] = {
    {
        "watch_dogs",
        "user-uploaded watch_dogs.exe (provided 2026-12-17)",
        "2985b12b1e931be0ba47d584c50957a92d8a8bac0022e22f88b6a7928fc8c154b"
    },
    {
        "Disrupt_b64",
        "user-uploaded Disrupt_b64.dll (provided 2026-12-17)",
        "684bccb108c01ef47f6c914cf0a8d477e44a548b5e1e967cda4de23229700f62"
    },
    {
        "watch_dogs",
        "community-reported SteamRIP v1.06.329 reference (unverified)",
        "310411adfaf417dcc70dd16382924a3bc17b575938b8f85e370dc6164ec77fcb"
    },
    {
        "Disrupt_b64",
        "community-reported SteamRIP v1.06.329 reference (unverified)",
        "e1505f9f7f130bacd449eb74d96c30619cdf0fc10f1cad97e01e4397e688a541"
    }
};

static const size_t w64_known_game_sha256_count =
    sizeof(w64_known_game_sha256) / sizeof(w64_known_game_sha256[0]);
