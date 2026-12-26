// Adresses du jeu en RDRAM pour la region active (EU, US ou JP). La table est dans game_addresses.def.
#pragma once

#include <cstdint>

namespace tgo {

struct GameAddresses {
#define X(name, eu, us, jp, description) uint32_t name;
#include "game_addresses.def"
#undef X
};

inline constexpr GameAddresses kAddressesEu{
#define X(name, eu, us, jp, description) .name = eu,
#include "game_addresses.def"
#undef X
};

inline constexpr GameAddresses kAddressesUs{
#define X(name, eu, us, jp, description) .name = us,
#include "game_addresses.def"
#undef X
};

inline constexpr GameAddresses kAddressesJp{
#define X(name, eu, us, jp, description) .name = jp,
#include "game_addresses.def"
#undef X
};

// Choisie par set_active_version (game_version.hpp), avant le demarrage du jeu et de ses threads.
inline const GameAddresses* g_active_addresses = nullptr;

inline const GameAddresses& addresses() {
    return *g_active_addresses;
}

} // namespace tgo
