#pragma once

#if !defined(GIGA_FLOOR_SELF_cryo_vault) && !defined(GIGA_FLOOR_SEAM)
#error "cryo_vault.h: заголовок модуля этажа включён вне его папки и вне шва регистрации — модули этажей друг друга не видят (floors.md, Module folders)"
#endif

#include <cstdint>
#include <vector>

#include "game/floor_window.h"
#include "world/gravity.h"

namespace giga {
class World;
}

namespace giga::game {

inline constexpr GravityRegime kCryo_vaultGravity = GravityRegime::NegZ;

inline constexpr int kCryo_vaultGroundCoord = 3;

inline constexpr FloorSpec kCryo_vaultRules{
    FloorKind::Cryo_vault, "CryoVault", 64, {2, 3, 1, 2, 1}, 0.55f, 22, 60
};

inline constexpr std::uint32_t kCryo_vaultGenVersion = 1;

void cryo_vault_declare_rules(World& world, int number, const FloorSpec& spec,
                              std::uint32_t seed);

void cryo_vault_apply_rules(World& world, int number, const FloorSpec& spec,
                            std::uint32_t seed);

void generate_cryo_vault_floor(World& world, int number, const FloorSpec& spec,
                               std::uint32_t seed);

struct Doorway;
std::uint32_t cryo_vault_doorways(int number, std::uint32_t seed,
                                  std::vector<Doorway>& out);

struct FloorRooms;
std::uint32_t cryo_vault_rooms(int number, std::uint32_t seed, FloorRooms& out,
                               const FloorSpec* spec = nullptr);

std::uint32_t cryo_vault_place(const FloorPlaceCtx& ctx);

}

