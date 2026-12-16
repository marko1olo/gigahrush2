#include "game/floors/cryo_vault/cryo_vault.h"

#include "core/rng.h"
#include "core/wrap.h"
#include "ecs/components.h"
#include "world/anchor.h"
#include "world/gravity.h"
#include "world/lattice.h"
#include "world/surface.h"
#include "world/types.h"
#include "world/world.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

namespace giga::game {

namespace {

inline constexpr int kCvWalkZ = 3;
inline constexpr int kCvVaultY0 = 20;
inline constexpr int kCvVaultY1 = 58;
inline constexpr int kCvVaultY2 = 96;
inline constexpr int kCvVaultW = 17;
inline constexpr int kCvRingX0 = 12;
inline constexpr int kCvRingX1 = 115;
inline constexpr int kCvCcuX = 60;
inline constexpr int kCvCcuY = 78;
inline constexpr int kCvArmX = 20;
inline constexpr int kCvArmY = 78;
inline constexpr int kCvSanX = 100;
inline constexpr int kCvSanY = 78;
inline constexpr int kCvLab1X = 40;
inline constexpr int kCvLab2X = 88;
inline constexpr int kCvLabY = 100;
inline constexpr std::uint32_t kCvMaxLights = 300u;

inline std::uint8_t w8(int c) {
    return static_cast<std::uint8_t>(wrap_macro(c));
}

inline int cv_vault_y0(int vi) {
    if (vi == 0) return kCvVaultY0;
    if (vi == 1) return kCvVaultY1;
    return kCvVaultY2;
}

inline std::uint32_t cv_ci(int x, int y, int z) {
    return static_cast<std::uint32_t>(
        macro_index(wrap_macro(x), wrap_macro(y), wrap_macro(z)));
}

inline bool cv_bit_get(const std::vector<std::uint64_t>& bits,
                       std::uint32_t ci) {
    const std::size_t w = static_cast<std::size_t>(ci) >> 6;
    return w < bits.size() && ((bits[w] >> (ci & 63u)) & 1ull) != 0ull;
}

inline void cv_bit_set(std::vector<std::uint64_t>& bits, std::uint32_t ci) {
    const std::size_t w = static_cast<std::size_t>(ci) >> 6;
    if (w < bits.size()) bits[w] |= 1ull << (ci & 63u);
}

inline bool cv_cell_empty(const MacroGrid& grid, std::uint32_t ci) {
    return grid.types()[ci] == kCellAir || grid.masks()[ci].empty();
}

bool cv_headroom_clear(const MacroGrid& grid, int x, int y, int z) {
    const SubMask& up =
        grid.mask(wrap_macro(x), wrap_macro(y), wrap_macro(z + 1));
    return (up.words[0] | up.words[1] | up.words[2] | up.words[3]) == 0ull;
}

bool cv_cell_near_doorway(const MacroGrid& grid, int cx, int cy, int cz) {
    if (!grid.mask(cx + 1, cy, cz).empty() &&
        !grid.mask(cx - 1, cy, cz).empty())
        return true;
    if (!grid.mask(cx, cy + 1, cz).empty() &&
        !grid.mask(cx, cy - 1, cz).empty())
        return true;
    return false;
}

enum CvCrate : std::uint8_t {
    kCvCrateNone = 0,
    kCvCrateReactorSafe = 1,
    kCvCrateMilitary = 2,
    kCvCrateNii = 3,
    kCvCrateSafe = 4,
    kCvCrateSwitchboard = 5,
    kCvCrateGuard = 6,
    kCvCrateMed = 7,
    kCvCrateTech = 8,
    kCvCratePublic = 9,
    kCvCrateRoomStash = 10,
};

void cv_attach_crate(Registry& reg, Entity e, CvCrate kind, int number,
                     std::uint32_t seed) {
    if (kind == kCvCrateNone || e == entt::null) return;
    switch (kind) {
        case kCvCrateReactorSafe:
            (void)attach_crate(reg, e, container_row("reactor_core_safe"),
                               number, seed);
            break;
        case kCvCrateMilitary:
            (void)attach_crate(reg, e, container_row("military_locker"),
                               number, seed);
            break;
        case kCvCrateNii:
            (void)attach_crate(reg, e, container_row("nii_locker"), number,
                               seed);
            break;
        case kCvCrateSafe:
            (void)attach_crate(reg, e, container_row("safe"), number, seed);
            break;
        case kCvCrateSwitchboard:
            (void)attach_crate(reg, e, container_row("switchboard_box"),
                               number, seed);
            break;
        case kCvCrateGuard:
            (void)attach_crate(reg, e, container_row("guard_locker"), number,
                               seed);
            break;
        case kCvCrateMed:
            (void)attach_crate(reg, e, container_row("med_cabinet"), number,
                               seed);
            break;
        case kCvCrateTech:
            (void)attach_crate(reg, e, container_row("technical_closet"),
                               number, seed);
            break;
        case kCvCratePublic:
            (void)attach_crate(reg, e, container_row("public_box"), number,
                               seed);
            break;
        case kCvCrateRoomStash:
            (void)attach_crate(reg, e, container_row("room_stash"), number,
                               seed);
            break;
        default:
            break;
    }
}

Entity cv_place_wall_fixture(Registry& reg, const World& world, LayerId layer,
                             int wx, int wy, int wz, std::uint8_t wallFace,
                             PropId pid, float depthM, float heightShiftM,
                             CvCrate crateKind, int number,
                             std::uint32_t seed) {
    const MacroGrid& grid = world.grid();
    if (cv_cell_empty(grid, cv_ci(wx, wy, wz))) return entt::null;
    const SurfaceFace sf = surface_face_at(grid, wx, wy, wz, wallFace);
    if (sf.columns < 24) return entt::null;
    const int ax = anchor_face_axis(wallFace);
    const int dir = anchor_face_dir(wallFace);
    const int rx = wrap_macro(wx + (ax == 0 ? dir : 0));
    const int ry = wrap_macro(wy + (ax == 1 ? dir : 0));
    const int rz = wrap_macro(wz + (ax == 2 ? dir : 0));
    if (!cv_cell_empty(grid, cv_ci(rx, ry, rz))) return entt::null;
    const float recess =
        static_cast<float>(dir > 0 ? kSubDim - 1 - sf.layer : sf.layer) *
        kVoxelSize;
    const float slide = 0.5f * kCellSize - (0.5f * depthM + 0.02f);
    vec3 pos{
        (static_cast<float>(rx) + 0.5f) * kCellSize,
        (static_cast<float>(ry) + 0.5f) * kCellSize,
        (static_cast<float>(rz) + 0.5f) * kCellSize + heightShiftM,
    };
    if (ax == 0) pos.x += static_cast<float>(-dir) * (slide + recess);
    else if (ax == 1) pos.y += static_cast<float>(-dir) * (slide + recess);
    else pos.z += static_cast<float>(-dir) * (slide + recess);
    constexpr float kHalfPi = 1.5707963267948966f;
    constexpr float kPi = 3.1415926535897932f;
    const float yaw = ax == 0 ? (dir > 0 ? kHalfPi : -kHalfPi)
                              : (dir > 0 ? 0.0f : kPi);
    const Entity e = spawn_prop_from_id(reg, world, pos,
                                        anchor_from_surface(sf), pid, layer,
                                        yaw);
    cv_attach_crate(reg, e, crateKind, number, seed);
    return e;
}

bool cv_try_hang_light(Registry& reg, const World& world, LayerId layer,
                       std::vector<std::uint64_t>& occupied,
                       std::uint32_t& lightCount, int supX, int supY,
                       int supZ, std::uint8_t hangFace, PropId pid, LightId lid,
                       float dropM, float yaw) {
    if (lightCount >= kCvMaxLights) return false;
    const int ax = anchor_face_axis(hangFace);
    const int dir = anchor_face_dir(hangFace);
    const int wx = wrap_macro(supX);
    const int wy = wrap_macro(supY);
    const int wz = wrap_macro(supZ);
    const MacroGrid& grid = world.grid();
    if (cv_cell_empty(grid, cv_ci(wx, wy, wz))) return false;
    const int airX = wrap_macro(wx + (ax == 0 ? dir : 0));
    const int airY = wrap_macro(wy + (ax == 1 ? dir : 0));
    const int airZ = wrap_macro(wz + (ax == 2 ? dir : 0));
    const std::uint32_t ci = cv_ci(airX, airY, airZ);
    if (cv_bit_get(occupied, ci)) return false;
    if (!cv_cell_empty(grid, ci)) return false;
    const SurfaceFace sf = surface_face_at(grid, wx, wy, wz, hangFace);
    if (sf.columns < 12) return false;
    const Entity e = place_prop_hanging(reg, world, layer, wx, wy, wz,
                                        hangFace, pid, dropM, yaw);
    if (e == entt::null) return false;
    attach_prop_light(reg, e, lid);
    cv_bit_set(occupied, ci);
    ++lightCount;
    return true;
}

Entity cv_try_stand_prop(Registry& reg, const World& world, LayerId layer,
                         std::vector<std::uint64_t>& occupied,
                         std::uint32_t& lightCount, int number,
                         std::uint32_t seed, int floorX, int floorY,
                         int floorZ, std::uint8_t floorFace,
                         std::uint8_t backFace, PropId pid, InteractId iid,
                         LightId lid, CvCrate crateKind) {
    if (lid != kNoLight && lightCount >= kCvMaxLights) lid = kNoLight;
    const int ax = anchor_face_axis(floorFace);
    const int dir = anchor_face_dir(floorFace);
    const int airX = wrap_macro(floorX + (ax == 0 ? dir : 0));
    const int airY = wrap_macro(floorY + (ax == 1 ? dir : 0));
    const int airZ = wrap_macro(floorZ + (ax == 2 ? dir : 0));
    const std::uint32_t ci = cv_ci(airX, airY, airZ);
    if (cv_bit_get(occupied, ci)) return entt::null;
    const MacroGrid& grid = world.grid();
    if (!cv_cell_empty(grid, ci)) return entt::null;
    if (cv_cell_empty(grid, cv_ci(floorX, floorY, floorZ))) return entt::null;
    const SurfaceFace sff =
        surface_face_at(grid, floorX, floorY, floorZ, floorFace);
    if (sff.columns < 40 || sff.layer != kSubDim - 1) return entt::null;
    if (!cv_headroom_clear(grid, airX, airY, airZ)) return entt::null;
    if (cv_cell_near_doorway(grid, airX, airY, airZ)) return entt::null;
    const Entity e = place_prop_standing(reg, world, layer, floorX, floorY,
                                         floorZ, floorFace, backFace, pid);
    if (e == entt::null) return entt::null;
    if (crateKind != kCvCrateNone) {
        cv_attach_crate(reg, e, crateKind, number, seed);
    } else if (iid != kNoInteract) {
        attach_prop_interact(reg, e, iid);
    }
    if (lid != kNoLight) {
        attach_prop_light(reg, e, lid);
        ++lightCount;
    }
    cv_bit_set(occupied, ci);
    return e;
}

struct CvFurnSpec {
    PropId prop;
    InteractId interact;
};

constexpr CvFurnSpec kCvVerbFurn[] = {
    {PropId::Bench, interact_row("bench")},
    {PropId::ToiletPan, interact_row("toilet_pan")},
    {PropId::Sink, interact_row("sink")},
    {PropId::DrinkingFountain, interact_row("drinking_fountain")},
};

}

std::uint32_t cryo_vault_rooms(int number, std::uint32_t seed, FloorRooms& out,
                               const FloorSpec* spec) {
    std::int16_t decl[kVerbCount] = {};
    std::uint32_t n = 0u;

    for (int hub = 0; hub < kFastHubsPerFloor; ++hub) {
        std::uint8_t hx = 0u, hy = 0u;
        fast_hub_cell(hub, hx, hy);
        const int cx = static_cast<int>(hx);
        const int cy = static_cast<int>(hy);
        for (int v = 0; v < 3; ++v) {
            const int y0 = cv_vault_y0(v);
            const int dy = y0 < cy ? -8 : 8;
            for (int part = 0; part < 2; ++part) {
                for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
                decl[kVerbStore] = 24;
                decl[kVerbSleep] = 8;
                const std::uint16_t tag = kRoomTagHermetic;
                const std::uint16_t owner =
                    floor_room_owner(spec, seed, number, n, tag);
                const RoomBox box{
                    w8(cx - 8 + part * 9), w8(cy + dy + (dy < 0 ? -1 : 1)),
                    static_cast<std::uint8_t>(kCvWalkZ), 9u, 2u, 3u};
                if (room_declare(out, &box, 1, tag, owner, decl) != kNoRoom)
                    ++n;
            }
        }
    }

    for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
    decl[kVerbStore] = 20;
    decl[kVerbSocial] = 8;
    {
        const RoomBox boxes[2] = {
            RoomBox{w8(kCvCcuX - 8), w8(kCvCcuY - 6),
                    static_cast<std::uint8_t>(kCvWalkZ), 8u, 6u, 3u},
            RoomBox{w8(kCvCcuX + 1), w8(kCvCcuY - 6),
                    static_cast<std::uint8_t>(kCvWalkZ), 8u, 6u, 3u},
        };
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, kRoomTagHermetic);
        if (room_declare(out, boxes, 2, kRoomTagHermetic, owner, decl) !=
            kNoRoom)
            ++n;
    }

    for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
    decl[kVerbStore] = 22;
    decl[kVerbSocial] = 10;
    {
        const RoomBox box{w8(kCvArmX - 7), w8(kCvArmY - 5),
                          static_cast<std::uint8_t>(kCvWalkZ), 15u, 11u, 3u};
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, kRoomTagHermetic);
        if (room_declare(out, &box, 1, kRoomTagHermetic, owner, decl) !=
            kNoRoom)
            ++n;
    }

    for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
    decl[kVerbToilet] = 20;
    decl[kVerbDrink] = 16;
    {
        const RoomBox box{w8(kCvSanX - 6), w8(kCvSanY - 5),
                          static_cast<std::uint8_t>(kCvWalkZ), 13u, 11u, 3u};
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, 0u);
        if (room_declare(out, &box, 1, 0u, owner, decl) != kNoRoom) ++n;
    }

    for (int lab = 0; lab < 2; ++lab) {
        for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
        decl[kVerbStore] = 18;
        decl[kVerbSocial] = 12;
        const int lx = lab == 0 ? kCvLab1X : kCvLab2X;
        const RoomBox box{w8(lx - 11), w8(kCvLabY - 8),
                          static_cast<std::uint8_t>(kCvWalkZ), 23u, 17u, 3u};
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, 0u);
        if (room_declare(out, &box, 1, 0u, owner, decl) != kNoRoom) ++n;
    }

    for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
    decl[kVerbShelter] = 16;
    decl[kVerbStore] = 10;
    {
        const RoomBox box{w8(kCvRingX0 - 3), w8(kCvCcuY - 2),
                          static_cast<std::uint8_t>(kCvWalkZ), 3u, 5u, 3u};
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, kRoomTagHermetic);
        if (room_declare(out, &box, 1, kRoomTagHermetic, owner, decl) !=
            kNoRoom)
            ++n;
    }

    for (std::size_t i = 0; i < kVerbCount; ++i) decl[i] = 0;
    decl[kVerbStore] = 8;
    {
        const RoomBox box{w8(kCvRingX1 + 2), w8(kCvCcuY - 2),
                          static_cast<std::uint8_t>(kCvWalkZ), 3u, 5u, 3u};
        const std::uint16_t owner =
            floor_room_owner(spec, seed, number, n, 0u);
        if (room_declare(out, &box, 1, 0u, owner, decl) != kNoRoom) ++n;
    }

    return n;
}

std::uint32_t cryo_vault_place(const FloorPlaceCtx& ctx) {
    if (ctx.rooms.size() < 8u) return 0u;
    Registry& reg = ctx.reg;
    const World& world = ctx.world;
    const LayerId layer = ctx.layer;
    const std::uint32_t salt =
        hash_u32(ctx.seed ^ (static_cast<std::uint32_t>(ctx.number) * 0x9E3779B9u) ^
                 0x63727931u);
    std::uint32_t laySalt =
        hash_u32(ctx.seed ^ (static_cast<std::uint32_t>(ctx.number) * 0x9E3779B9u) ^
                 0x63727930u);
    if (laySalt == 0u) laySalt = 0x63727930u;
    const int sealedVault = static_cast<int>(laySalt & 3u);
    const int s1Idx = static_cast<int>((laySalt >> 2) & 3u);

    const GravityFrame gf = steer_frame_of(&world.gravity());
    const std::uint8_t upFace = anchor_face_pack(gf.axis, gf.upSign);
    const std::uint8_t downFace = anchor_face_pack(gf.axis, -gf.upSign);

    std::vector<std::uint64_t> occupied(kMacroCells / 64u, 0ull);
    std::uint32_t lights = 0u;
    std::uint32_t placed = 0u;

    const LightId hubPrimary[4] = {
        light_row("lift_beacon_cyan"),
        light_row("sodium_depot_lamp"),
        light_row("quartz_uv_lamp"),
        light_row("lift_beacon_red"),
    };
    for (int hub = 0; hub < kFastHubsPerFloor; ++hub) {
        std::uint8_t hx = 0u, hy = 0u;
        fast_hub_cell(hub, hx, hy);
        const int cx = static_cast<int>(hx);
        const int cy = static_cast<int>(hy);
        const std::uint32_t lh =
            spatial_hash(cx, cy, ctx.number, salt ^ 0x637u);

        if (cv_try_hang_light(reg, world, layer, occupied, lights, cx + 2,
                              cy + 2, 5, downFace, PropId::BareBulb,
                              hubPrimary[hub & 3], 0.25f, 0.0f))
            ++placed;
        if (cv_try_hang_light(reg, world, layer, occupied, lights, cx - 2,
                              cy - 2, 5, downFace, PropId::FloodLamp,
                              light_row("emergency_red_plafon"), 0.2f, 0.0f))
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              lh ^ 0xC1u, cx + 3, cy + 3, 2, upFace,
                              anchor_face_pack(0, -1), PropId::Terminal,
                              interact_row("terminal"),
                              light_row("terminal"), kCvCrateNone) !=
            entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              lh ^ 0xC2u, cx - 3, cy + 3, 2, upFace,
                              anchor_face_pack(0, +1), PropId::MetalChair,
                              kNoInteract, kNoLight, kCvCrateNone) !=
            entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              lh ^ 0xC3u, cx + 3, cy - 3, 2, upFace,
                              anchor_face_pack(0, -1), PropId::SupplyCrate,
                              kNoInteract, kNoLight, kCvCrateGuard) !=
            entt::null)
            ++placed;
        if (cv_place_wall_fixture(reg, world, layer, cx + 4, cy - 4, 4,
                                  anchor_face_pack(0, -1),
                                  PropId::SignLiftShaft, 0.040f, 0.28f,
                                  kCvCrateNone, ctx.number, lh) != entt::null)
            ++placed;
        if (cv_place_wall_fixture(reg, world, layer, cx - 4, cy + 4, 4,
                                  anchor_face_pack(0, +1),
                                  PropId::ElectricalShield, 0.279f, 0.20f,
                                  kCvCrateNone, ctx.number, lh) != entt::null)
            ++placed;
    }

    for (int vi = 0; vi < 3; ++vi) {
        const int y0 = cv_vault_y0(vi);
        const bool sealed = vi == sealedVault;
        for (int x = kCvRingX0 + 4; x <= kCvRingX1 - 4; x += 12) {
            const LightId lid = sealed
                ? light_row("emergency_red_plafon")
                : light_row("quartz_uv_lamp");
            if (cv_try_hang_light(reg, world, layer, occupied, lights, x,
                                  y0 + kCvVaultW / 2, 10, downFace,
                                  PropId::FloodLamp, lid, 0.18f, 0.0f))
                ++placed;
        }
        const int bankX = kCvRingX0 + 6;
        for (int row = 0; row < 3; ++row) {
            const CvCrate ck = sealed
                ? kCvCrateNone
                : (row == 0 ? kCvCrateReactorSafe
                            : (row == 1 ? kCvCrateNii : kCvCrateSafe));
            if (cv_try_stand_prop(reg, world, layer, occupied, lights,
                                  ctx.number,
                                  salt ^ static_cast<std::uint32_t>(vi * 61 + row),
                                  bankX + row * 2, y0 + 2, 2, upFace,
                                  anchor_face_pack(1, +1), PropId::HeavyBox,
                                  kNoInteract, kNoLight, ck) != entt::null)
                ++placed;
        }
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ static_cast<std::uint32_t>(0x5100u + vi),
                              kCvRingX0 + 14, y0 + kCvVaultW - 3, 2, upFace,
                              anchor_face_pack(0, +1), PropId::PowerTransformer,
                              kNoInteract, kNoLight, kCvCrateNone) !=
            entt::null)
            ++placed;
    }

    static constexpr int kS1[4][2] = {
        {30, 30}, {98, 30}, {30, 98}, {98, 98},
    };
    {
        const int sx = kS1[s1Idx][0];
        const int sy = kS1[s1Idx][1];
        if (cv_try_hang_light(reg, world, layer, occupied, lights, sx, sy, 6,
                              downFace, PropId::BareBulb,
                              light_row("emergency_red_plafon"), 0.14f, 0.0f))
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ 0x51C1u, sx - 1, sy - 1, 2, upFace,
                              anchor_face_pack(0, +1), PropId::SupplyCrate,
                              kNoInteract, kNoLight, kCvCrateReactorSafe) !=
            entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ 0x51C2u, sx + 1, sy + 1, 2, upFace,
                              anchor_face_pack(0, -1), PropId::WoodBox,
                              kNoInteract, kNoLight, kCvCrateRoomStash) !=
            entt::null)
            ++placed;
    }

    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xA01u, kCvCcuX - 5, kCvCcuY, 2, upFace,
                          anchor_face_pack(0, +1), PropId::Terminal,
                          interact_row("terminal"), light_row("terminal"),
                          kCvCrateNone) != entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xA02u, kCvCcuX - 5, kCvCcuY + 2, 2, upFace,
                          anchor_face_pack(0, +1), PropId::MetalChair,
                          kNoInteract, kNoLight, kCvCrateNone) != entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xA03u, kCvCcuX + 5, kCvCcuY - 2, 2, upFace,
                          anchor_face_pack(0, -1), PropId::Radiator,
                          kNoInteract, kNoLight, kCvCrateNone) != entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xA04u, kCvCcuX + 5, kCvCcuY + 2, 2, upFace,
                          anchor_face_pack(0, -1), PropId::KitchenTable,
                          interact_row("kitchen_table"), kNoLight,
                          kCvCrateNone) != entt::null)
        ++placed;
    if (cv_place_wall_fixture(reg, world, layer, kCvCcuX - 8, kCvCcuY - 6, 4,
                              anchor_face_pack(1, -1), PropId::NoticeBoard,
                              0.080f, 0.24f, kCvCrateNone, ctx.number,
                              salt ^ 0xA05u) != entt::null)
        ++placed;

    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xB01u, kCvArmX - 4, kCvArmY - 2, 2, upFace,
                          anchor_face_pack(0, +1), PropId::SupplyCrate,
                          kNoInteract, kNoLight, kCvCrateMilitary) !=
        entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xB02u, kCvArmX + 4, kCvArmY - 2, 2, upFace,
                          anchor_face_pack(0, -1), PropId::SupplyCrate,
                          kNoInteract, kNoLight, kCvCrateMilitary) !=
        entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xB03u, kCvArmX, kCvArmY + 2, 2, upFace,
                          anchor_face_pack(1, -1), PropId::Workbench,
                          interact_row("workbench"), kNoLight,
                          kCvCrateNone) != entt::null)
        ++placed;
    if (cv_place_wall_fixture(reg, world, layer, kCvArmX - 7, kCvArmY + 5, 4,
                              anchor_face_pack(1, +1), PropId::SignDanger6000v,
                              0.040f, 0.28f, kCvCrateNone, ctx.number,
                              salt ^ 0xB04u) != entt::null)
        ++placed;

    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xD01u, kCvSanX - 3, kCvSanY - 2, 2, upFace,
                          anchor_face_pack(0, +1), PropId::ToiletPan,
                          interact_row("toilet_pan"), kNoLight,
                          kCvCrateNone) != entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xD02u, kCvSanX + 3, kCvSanY - 2, 2, upFace,
                          anchor_face_pack(0, -1), PropId::Sink,
                          interact_row("sink"), kNoLight, kCvCrateNone) !=
        entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xD03u, kCvSanX, kCvSanY + 3, 2, upFace,
                          anchor_face_pack(1, +1), PropId::Radiator,
                          kNoInteract, kNoLight, kCvCrateNone) != entt::null)
        ++placed;
    if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                          salt ^ 0xD04u, kCvSanX - 4, kCvSanY + 3, 2, upFace,
                          anchor_face_pack(1, +1), PropId::Bench,
                          interact_row("bench"), kNoLight, kCvCrateNone) !=
        entt::null)
        ++placed;

    for (int lab = 0; lab < 2; ++lab) {
        const int lx = lab == 0 ? kCvLab1X : kCvLab2X;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ static_cast<std::uint32_t>(0xE01u + lab),
                              lx - 6, kCvLabY - 4, 2, upFace,
                              anchor_face_pack(0, +1), PropId::LabBench,
                              interact_row("lab_bench"), kNoLight,
                              kCvCrateNone) != entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ static_cast<std::uint32_t>(0xE11u + lab),
                              lx + 6, kCvLabY - 4, 2, upFace,
                              anchor_face_pack(0, -1), PropId::Autoclave,
                              interact_row("lab_bench"), kNoLight,
                              kCvCrateNone) != entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ static_cast<std::uint32_t>(0xE21u + lab),
                              lx, kCvLabY + 4, 2, upFace,
                              anchor_face_pack(1, -1), PropId::MetalChair,
                              kNoInteract, kNoLight, kCvCrateNone) !=
            entt::null)
            ++placed;
        if (cv_try_stand_prop(reg, world, layer, occupied, lights, ctx.number,
                              salt ^ static_cast<std::uint32_t>(0xE31u + lab),
                              lx + 8, kCvLabY + 4, 2, upFace,
                              anchor_face_pack(1, -1), PropId::Radiator,
                              kNoInteract, kNoLight, kCvCrateNone) !=
            entt::null)
            ++placed;
        if (cv_place_wall_fixture(reg, world, layer, lx - 11, kCvLabY, 4,
                                  anchor_face_pack(0, +1),
                                  PropId::SignBiohazard, 0.040f, 0.28f,
                                  kCvCrateNone, ctx.number,
                                  salt ^ static_cast<std::uint32_t>(0xE41u + lab)) !=
            entt::null)
            ++placed;
        if (cv_try_hang_light(reg, world, layer, occupied, lights, lx,
                              kCvLabY, 6, downFace, PropId::FloodLamp,
                              light_row("quartz_uv_lamp"), 0.16f, 0.0f))
            ++placed;
    }

    for (std::size_t ri = 0u; ri < ctx.rooms.size(); ++ri) {
        const RoomId id = static_cast<RoomId>(ri + 1u);
        const auto rboxes = ctx.rooms.room_boxes(id);
        if (rboxes.empty() || rboxes.size() >= 4u) continue;
        const auto decl = ctx.rooms.room_declared(id);
        const std::uint32_t rh =
            hash_u32(salt ^ (static_cast<std::uint32_t>(id) * 0x85EBCA6Bu));

        StandSpot spots[kMaxStandSpots];
        const int nSpots = room_stand_spots(world, ctx.rooms, id,
                                            rh ^ 0x51ED270Bu, spots,
                                            kMaxStandSpots);
        int used = 0;
        for (const CvFurnSpec& fs : kCvVerbFurn) {
            if (used >= nSpots) break;
            if (!interact_fits_room(fs.interact, decl)) continue;
            for (int si = used; si < nSpots; ++si) {
                const StandSpot& sp = spots[si];
                if (cv_try_stand_prop(reg, world, layer, occupied, lights,
                                      ctx.number, rh, sp.cx, sp.cy, sp.cz,
                                      sp.floorFace, sp.backFace, fs.prop,
                                      fs.interact, kNoLight,
                                      kCvCrateNone) != entt::null) {
                    std::swap(spots[used], spots[si]);
                    ++used;
                    ++placed;
                    break;
                }
            }
        }
        if (used < nSpots) {
            const StandSpot& sp = spots[used];
            const CvCrate ck = (ctx.rooms.room_tags(id) & kRoomTagHermetic) != 0u
                ? kCvCrateNii
                : kCvCratePublic;
            if (cv_try_stand_prop(reg, world, layer, occupied, lights,
                                  ctx.number, rh ^ 0xC2B2AE35u, sp.cx, sp.cy,
                                  sp.cz, sp.floorFace, sp.backFace,
                                  PropId::SupplyCrate, kNoInteract, kNoLight,
                                  ck) != entt::null) {
                ++used;
                ++placed;
            }
        }
    }

    std::printf(
        "[cryo_vault] вещей %u, ламп %u (потолок %u), зон %zu; гермозал под "
        "замком %d, тайник S1 %d\n",
        placed, lights, kCvMaxLights, ctx.rooms.size(), sealedVault, s1Idx);
    return placed;
}

}

