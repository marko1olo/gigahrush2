#include "game/floors/cryo_vault/cryo_vault.h"

#include "core/rng.h"
#include "core/wrap.h"
#include "world/lattice.h"
#include "world/materials.h"
#include "world/matter_stamp.h"
#include "world/stain.h"
#include "world/subfield.h"
#include "world/types.h"
#include "world/world.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace giga::game {

namespace {

struct CvMats {
    CellType acid;
    CellType concrete;
    CellType dirty_concrete;
    CellType door_hermetic;
    CellType door_steel;
    CellType glass;
    CellType painted_concrete;
    CellType pipe_metal;
    CellType plaster;
    CellType rubble;
    CellType rubber_floor;
    CellType rust;
    CellType slab_tan;
    CellType tin;
    CellType toxic_gas;
    CellType tread;
    CellType water;
    CellType white_ceramic_tile;
};

const CvMats& mats() {
    static const CvMats m{
        material_row("acid"),
        material_row("concrete"),
        material_row("dirty_concrete"),
        material_row("door_hermetic"),
        material_row("door_steel"),
        material_row("glass"),
        material_row("painted_concrete"),
        material_row("pipe_metal"),
        material_row("plaster"),
        material_row("rubble"),
        material_row("rubber_floor"),
        material_row("rust"),
        material_row("slab_tan"),
        material_row("tin"),
        material_row("toxic_gas"),
        material_row("tread"),
        material_row("water"),
        material_row("white_ceramic_tile")};
    return m;
}

inline constexpr int kDim = kMacroDim;
inline constexpr int kBaseZ = 2;
inline constexpr int kWalkZ = 3;
inline constexpr int kWalk2Z = 9;
inline constexpr int kWalk2CeilZ = 14;
inline constexpr int kVaultH = 8;
inline constexpr int kVaultW = 17;
inline constexpr int kVaultY0 = 20;
inline constexpr int kVaultY1 = 58;
inline constexpr int kVaultY2 = 96;
inline constexpr int kRingX0 = 12;
inline constexpr int kRingX1 = 115;
inline constexpr int kCcuX = 60;
inline constexpr int kCcuY = 78;
inline constexpr int kArmX = 20;
inline constexpr int kArmY = 78;
inline constexpr int kSanX = 100;
inline constexpr int kSanY = 78;
inline constexpr int kLab1X = 40;
inline constexpr int kLab2X = 88;
inline constexpr int kLabY = 100;
inline constexpr int kLabW = 11;
inline constexpr int kLabH = 8;

inline constexpr std::uint64_t kAllBits = ~std::uint64_t{0};
inline constexpr std::uint64_t kWallY34 = 0x000000FFFF000000ull;
inline constexpr std::uint64_t kWallX34 = 0x1818181818181818ull;
inline constexpr std::uint64_t kEdgeY0 = 0x00000000000000FFull;
inline constexpr std::uint64_t kEdgeY7 = 0xFF00000000000000ull;
inline constexpr std::uint64_t kEdgeX0 = 0x0101010101010101ull;
inline constexpr std::uint64_t kEdgeX7 = 0x8080808080808080ull;
inline constexpr std::uint64_t kGrateBars = 0x5555555555555555ull;
inline constexpr std::uint64_t kFixture4x4 = 0x00003C3C3C3C0000ull;
inline constexpr std::uint64_t kCellarGrate = 0x003C7E7E7E3C0000ull;

inline constexpr int kStepH[32] = {
    0, 0, 1, 1, 2, 2, 3, 3,
    3, 3, 3, 3, 4, 5, 6, 7,
    8, 8, 9, 9, 10, 10, 11, 11,
    11, 11, 11, 11, 12, 13, 14, 15,
};

inline std::uint8_t w8(int c) {
    return static_cast<std::uint8_t>(wrap_macro(c));
}

inline std::uint32_t cv_seed_salt(std::uint32_t seed, int number) {
    const std::uint32_t s =
        hash_u32(seed ^ (static_cast<std::uint32_t>(number) * 0x9E3779B9u) ^
                 0x63727930u);
    return s == 0u ? 0x63727930u : s;
}

struct CvSeedLayout {
    int sealedVault;
    int s1Idx;
    int s2Idx;
    int s3Idx;
    int collectorSide;
    int labBreach;
};

inline CvSeedLayout cv_layout_of(std::uint32_t seed, int number) {
    const std::uint32_t s = cv_seed_salt(seed, number);
    return CvSeedLayout{
        static_cast<int>(s & 3u),
        static_cast<int>((s >> 2) & 3u),
        static_cast<int>((s >> 4) & 3u),
        static_cast<int>((s >> 6) & 3u),
        static_cast<int>((s >> 8) & 1u),
        static_cast<int>((s >> 9) & 1u),
    };
}

inline int cv_abs(int v) { return v < 0 ? -v : v; }

inline int cv_vault_y0(int vi) {
    if (vi == 0) return kVaultY0;
    if (vi == 1) return kVaultY1;
    return kVaultY2;
}

inline SubMask wall_section(int axis) {
    SubMask m;
    const std::uint64_t pat = axis == 0 ? kWallX34 : kWallY34;
    for (std::size_t wz = 0; wz < kSubMaskWords; ++wz) m.words[wz] = pat;
    return m;
}

void stamp_thin_wall(MacroGrid& g, SubField<CellType>& sm, int x, int y, int z,
                     int axis, CellType mat) {
    const std::uint64_t pat = axis == 0 ? kWallX34 : kWallY34;
    for (int wz = 0; wz < kSubDim; ++wz) put_bits(g, sm, x, y, z, wz, pat, mat);
}

void stamp_rail(MacroGrid& g, SubField<CellType>& sm, int x, int y, int walkZ,
                std::uint64_t edgeBits) {
    put_bits(g, sm, x, y, walkZ, 0, edgeBits, mats().pipe_metal);
    put_bits(g, sm, x, y, walkZ, 1, edgeBits, mats().rust);
}

inline bool cv_in_vault(int vi, int x, int y) {
    const int y0 = cv_vault_y0(vi);
    return x >= kRingX0 && x <= kRingX1 && y >= y0 && y < y0 + kVaultW;
}

inline bool cv_in_vault_wall(int vi, int x, int y) {
    const int y0 = cv_vault_y0(vi);
    return x >= kRingX0 - 1 && x <= kRingX1 + 1 && y >= y0 - 1 &&
           y <= y0 + kVaultW;
}

inline bool cv_in_room(int cx, int cy, int w, int h, int x, int y) {
    return x >= cx - w && x <= cx + w && y >= cy - h && y <= cy + h;
}

inline bool cv_in_service_room(int x, int y) {
    if (cv_in_room(kCcuX, kCcuY, 8, 6, x, y)) return true;
    if (cv_in_room(kArmX, kArmY, 7, 5, x, y)) return true;
    if (cv_in_room(kSanX, kSanY, 6, 5, x, y)) return true;
    if (cv_in_room(kLab1X, kLabY, kLabW, kLabH, x, y)) return true;
    if (cv_in_room(kLab2X, kLabY, kLabW, kLabH, x, y)) return true;
    return false;
}

inline bool cv_in_stairwell(int x, int y) {
    static constexpr int kStairs[4][2] = {
        {16, 16}, {112, 16}, {16, 112}, {112, 112},
    };
    for (const auto& st : kStairs) {
        if (cv_abs(st[0] - x) <= 3 && cv_abs(st[1] - y) <= 2) return true;
    }
    return false;
}

void cv_stamp_shell(MacroGrid& g, SubField<CellType>& sm) {
    const CellType shell = mats().concrete;
    const CellType inner = mats().dirty_concrete;
    for (int z = 0; z < kDim; ++z) {
        for (int y = 0; y < kDim; ++y) {
            for (int x = 0; x < kDim; ++x) {
                const bool border = x <= 1 || x >= kDim - 2 || y <= 1 ||
                                    y >= kDim - 2;
                if (z <= kBaseZ || border) {
                    put_cell(g, sm, x, y, z, shell);
                    continue;
                }
                put_cell(g, sm, x, y, z, z >= kWalk2CeilZ + 3 ? shell : inner);
            }
        }
    }
}

void cv_stamp_floors(MacroGrid& g, SubField<CellType>& sm,
                     const CvSeedLayout& lay) {
    for (int y = 2; y < kDim - 2; ++y) {
        for (int x = 2; x < kDim - 2; ++x) {
            CellType top = mats().dirty_concrete;
            if (cv_in_vault_wall(0, x, y) || cv_in_vault_wall(1, x, y) ||
                cv_in_vault_wall(2, x, y)) {
                top = mats().slab_tan;
            } else if (cv_in_service_room(x, y)) {
                top = mats().rubber_floor;
            } else if (cv_in_stairwell(x, y)) {
                top = mats().slab_tan;
            }
            put_bits(g, sm, x, y, kBaseZ, 7, kAllBits, top);
        }
    }

    for (int vi = 0; vi < 3; ++vi) {
        const bool sealed = vi == lay.sealedVault;
        const int y0 = cv_vault_y0(vi);
        for (int y = y0; y < y0 + kVaultW; ++y) {
            for (int x = kRingX0; x <= kRingX1; ++x) {
                const bool onGrid = (x - kRingX0) % 6 == 0;
                put_bits(g, sm, x, y, kWalkZ - 1, 6, kAllBits,
                         mats().dirty_concrete);
                put_bits(g, sm, x, y, kWalkZ - 1, 7, kAllBits,
                         onGrid ? mats().tread : mats().slab_tan);
                if (sealed && (x - kRingX0) % 4 == 0) {
                    for (int wz = 0; wz < 4; ++wz)
                        put_bits(g, sm, x, y, kWalkZ + 4, wz, kGrateBars,
                                 mats().rubble);
                }
            }
        }
    }

    for (int y = kVaultY0 - 4; y < kVaultY2 + kVaultW + 4; ++y) {
        for (int x = kRingX0; x <= kRingX1; ++x) {
            bool inAnyVault = false;
            for (int vi = 0; vi < 3; ++vi)
                if (cv_in_vault(vi, x, y)) inAnyVault = true;
            if (inAnyVault) continue;
            put_bits(g, sm, x, y, kWalk2Z - 1, 6, kAllBits,
                     mats().dirty_concrete);
            put_bits(g, sm, x, y, kWalk2Z - 1, 7, kAllBits, mats().tread);
        }
    }
}

void cv_stamp_vault_walls(MacroGrid& g, SubField<CellType>& sm,
                          const CvSeedLayout& lay) {
    const CellType wallMat = mats().painted_concrete;
    const CellType herm = mats().door_hermetic;
    for (int vi = 0; vi < 3; ++vi) {
        const int y0 = cv_vault_y0(vi);
        const int y1 = y0 + kVaultW - 1;
        const bool sealed = vi == lay.sealedVault;
        for (int x = kRingX0 - 1; x <= kRingX1 + 1; ++x) {
            for (int z = kWalkZ; z < kWalkZ + kVaultH; ++z) {
                const bool doorBand = sealed && z >= kWalkZ && z < kWalkZ + 3;
                const CellType m = doorBand ? herm
                    : ((z == kWalkZ + kVaultH - 1) ? mats().tin : wallMat);
                stamp_thin_wall(g, sm, x, y0 - 1, z, 1, m);
                stamp_thin_wall(g, sm, x, y1 + 1, z, 1, m);
            }
        }
        for (int y = y0 - 1; y <= y1 + 1; ++y) {
            for (int z = kWalkZ; z < kWalkZ + kVaultH; ++z) {
                const bool doorBand = sealed && z >= kWalkZ && z < kWalkZ + 3;
                const CellType m = doorBand ? herm
                    : ((z == kWalkZ + kVaultH - 1) ? mats().tin : wallMat);
                stamp_thin_wall(g, sm, kRingX0 - 1, y, z, 0, m);
                stamp_thin_wall(g, sm, kRingX1 + 1, y, z, 0, m);
            }
        }
        const int doorX = kRingX0 + 8;
        for (int z = kWalkZ; z < kWalkZ + 2; ++z) {
            g.clear_cell(wrap_macro(doorX), wrap_macro(y0 - 1), z);
            g.clear_cell(wrap_macro(doorX), wrap_macro(y1 + 1), z);
        }
        const int glassX0 = kRingX0 + 3;
        const int glassX1 = kRingX1 - 3;
        for (int x = glassX0; x <= glassX1; x += 2) {
            for (int z = kWalkZ + 3; z < kWalkZ + kVaultH - 1; ++z) {
                stamp_thin_wall(g, sm, x, y0 - 1, z, 1, mats().glass);
                stamp_thin_wall(g, sm, x, y1 + 1, z, 1, mats().glass);
            }
        }
    }
}

void cv_stamp_walkway_rails(MacroGrid& g, SubField<CellType>& sm) {
    for (int y = kVaultY0 - 4; y < kVaultY2 + kVaultW + 4; ++y) {
        for (int x = kRingX0; x <= kRingX1; ++x) {
            bool inAnyVault = false;
            for (int vi = 0; vi < 3; ++vi)
                if (cv_in_vault(vi, x, y)) inAnyVault = true;
            if (inAnyVault) continue;
            if (x == kRingX0) stamp_rail(g, sm, x, y, kWalk2Z, kEdgeX0);
            if (x == kRingX1) stamp_rail(g, sm, x, y, kWalk2Z, kEdgeX7);
        }
    }
    for (int yLine : {kVaultY0 - 4, kVaultY2 + kVaultW + 3}) {
        for (int x = kRingX0; x <= kRingX1; ++x) {
            bool inAnyVault = false;
            for (int vi = 0; vi < 3; ++vi)
                if (cv_in_vault(vi, x, yLine)) inAnyVault = true;
            if (inAnyVault) continue;
            stamp_rail(g, sm, x, yLine, kWalk2Z, kEdgeY0);
            stamp_rail(g, sm, x, yLine + 1, kWalk2Z, kEdgeY7);
        }
    }
}

void cv_stamp_service_rooms(MacroGrid& g, SubField<CellType>& sm) {
    struct RoomSpec {
        int cx, cy, w, h;
        CellType wall;
    };
    const RoomSpec rooms[5] = {
        {kCcuX, kCcuY, 8, 6, mats().painted_concrete},
        {kArmX, kArmY, 7, 5, mats().door_steel},
        {kSanX, kSanY, 6, 5, mats().white_ceramic_tile},
        {kLab1X, kLabY, kLabW, kLabH, mats().glass},
        {kLab2X, kLabY, kLabW, kLabH, mats().glass},
    };
    for (const RoomSpec& rs : rooms) {
        for (int dy = -rs.h; dy <= rs.h; ++dy) {
            for (int dx = -rs.w; dx <= rs.w; ++dx) {
                const int x = rs.cx + dx;
                const int y = rs.cy + dy;
                const bool border =
                    cv_abs(dx) == rs.w || cv_abs(dy) == rs.h;
                if (!border) continue;
                for (int z = kWalkZ; z < kWalkZ + 3; ++z) {
                    const bool door = cv_abs(dy) == rs.h &&
                                      cv_abs(dx) <= 1;
                    if (door) {
                        g.clear_cell(wrap_macro(x), wrap_macro(y), z);
                        continue;
                    }
                    stamp_thin_wall(g, sm, x, y, z,
                                    cv_abs(dx) == rs.w ? 0 : 1, rs.wall);
                }
            }
        }
    }
}

void cv_stamp_stairwells(MacroGrid& g, SubField<CellType>& sm) {
    static constexpr int kStairs[4][2] = {
        {16, 16}, {112, 16}, {16, 112}, {112, 112},
    };
    for (const auto& st : kStairs) {
        const int x0 = st[0] - 3;
        const int y0 = st[1] - 2;
        for (int f = 0; f < 4; ++f) {
            const int wz = kWalkZ + 2 * f;
            const bool goPosX = (f & 1) == 0;
            const int landX = goPosX ? x0 : (x0 + 5);
            for (int dy = 0; dy < 4; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    put_bits(g, sm, landX + dx, y0 + dy, wz - 1, 6, kAllBits,
                             mats().dirty_concrete);
                    put_bits(g, sm, landX + dx, y0 + dy, wz - 1, 7, kAllBits,
                             mats().tread);
                }
            }
            const int laneY = goPosX ? y0 : (y0 + 2);
            for (int t = 0; t < 32; ++t) {
                const int topH = wz * kSubDim + kStepH[t];
                const int cs = t >> 3;
                const int inC = t & 7;
                const int fx = goPosX ? (x0 + 1 + cs) : (x0 + 4 - cs);
                const int sx = goPosX ? inC : (7 - inC);
                std::uint64_t colMask = 0ull;
                for (int sy = 0; sy < kSubDim; ++sy)
                    colMask |= std::uint64_t{1} << (sy * kSubDim + sx);
                for (int row = 0; row < 2; ++row) {
                    for (int th = topH - 1; th <= topH; ++th) {
                        const CellType m = th == topH ? mats().tread
                                                      : mats().dirty_concrete;
                        put_bits(g, sm, fx, laneY + row, wrap_macro(th >> 3),
                                 th & 7, colMask, m);
                    }
                }
            }
        }
    }
}

void cv_stamp_cryo_collectors(MacroGrid& g, SubField<CellType>& sm,
                              const CvSeedLayout& lay) {
    static constexpr int kCollectors[4][2] = {
        {36, 40}, {92, 40}, {36, 84}, {92, 84},
    };
    for (int ci = 0; ci < 4; ++ci) {
        const int cx = kCollectors[ci][0];
        const int cy = kCollectors[ci][1];
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int x = cx + dx;
                const int y = cy + dy;
                const bool rim = cv_abs(dx) == 2 || cv_abs(dy) == 2;
                for (int z = kWalkZ; z <= kWalkZ + 2; ++z) {
                    if (!rim) continue;
                    const CellType m = z == kWalkZ + 2 ? mats().tin
                                                       : mats().glass;
                    stamp_thin_wall(g, sm, x, y, z,
                                    cv_abs(dx) == 2 ? 0 : 1, m);
                }
            }
        }
        for (int z = kWalkZ; z <= kWalkZ + 1; ++z) {
            g.clear_cell(wrap_macro(cx), wrap_macro(cy), z);
        }
        if (ci == lay.labBreach) {
            for (int wz = 0; wz < kSubDim; ++wz)
                put_bits(g, sm, cx, cy - 2, kWalkZ + 1, wz, kFixture4x4,
                         mats().rust);
        }
    }
}

void cv_stamp_service_boxes(MacroGrid& g, SubField<CellType>& sm,
                            const CvSeedLayout& lay) {
    static constexpr int kBoxes[3][2] = {
        {28, 64}, {64, 30}, {100, 64},
    };
    for (int bi = 0; bi < 3; ++bi) {
        if (bi != lay.s3Idx) continue;
        const int bx = kBoxes[bi][0];
        const int by = kBoxes[bi][1];
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int x = bx + dx;
                const int y = by + dy;
                const bool side = cv_abs(dx) == 2 || cv_abs(dy) == 2;
                put_bits(g, sm, x, y, kWalkZ - 1, 7, kAllBits, mats().tin);
                if (!side) continue;
                for (int z = kWalkZ; z <= kWalkZ + 1; ++z) {
                    const CellType m = ((x + y + z) & 1) == 0
                        ? mats().pipe_metal
                        : mats().rust;
                    stamp_thin_wall(g, sm, x, y, z,
                                    cv_abs(dx) == 2 ? 0 : 1, m);
                }
            }
        }
    }
}

void cv_stamp_secret_s1(MacroGrid& g, SubField<CellType>& sm,
                        const CvSeedLayout& lay) {
    static constexpr int kS1[4][2] = {
        {30, 30}, {98, 30}, {30, 98}, {98, 98},
    };
    const int sx = kS1[lay.s1Idx][0];
    const int sy = kS1[lay.s1Idx][1];
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int x = sx + dx;
            const int y = sy + dy;
            const bool border = cv_abs(dx) == 2 || cv_abs(dy) == 2;
            for (int z = kWalkZ; z <= kWalkZ + 2; ++z) {
                if (!border) continue;
                stamp_thin_wall(g, sm, x, y, z, cv_abs(dx) == 2 ? 0 : 1,
                                mats().plaster);
            }
            put_bits(g, sm, x, y, kWalkZ - 1, 7, kAllBits, mats().slab_tan);
        }
    }
    for (int z = kWalkZ; z < kWalkZ + 2; ++z)
        g.clear_cell(wrap_macro(sx), wrap_macro(sy - 2), z);
    for (int wz = 0; wz < 4; ++wz)
        put_bits(g, sm, sx, sy - 2, kWalkZ + 2, wz, kCellarGrate,
                 mats().rubble);
}

void cv_stamp_secret_s2(MacroGrid& g, SubField<CellType>& sm,
                        const CvSeedLayout& lay) {
    static constexpr int kS2[4][2] = {
        {64, 12}, {12, 64}, {116, 64}, {64, 116},
    };
    const int sx = kS2[lay.s2Idx][0];
    const int sy = kS2[lay.s2Idx][1];
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            const int x = sx + dx;
            const int y = sy + dy;
            const bool border = cv_abs(dx) == 3 || cv_abs(dy) == 3;
            const bool corner = cv_abs(dx) == 3 && cv_abs(dy) == 3;
            if (corner) continue;
            put_bits(g, sm, x, y, kWalkZ - 1, 7, kAllBits, mats().slab_tan);
            if (!border) continue;
            for (int z = kWalkZ; z <= kWalkZ + 2; ++z) {
                const CellType m = z == kWalkZ + 2 ? mats().tin
                    : (((x + y) & 1) == 0 ? mats().rust : mats().tin);
                stamp_thin_wall(g, sm, x, y, z, cv_abs(dx) == 3 ? 0 : 1, m);
            }
        }
    }
    for (int z = kWalkZ; z < kWalkZ + 2; ++z) {
        g.clear_cell(wrap_macro(sx), wrap_macro(sy - 3), z);
        g.clear_cell(wrap_macro(sx), wrap_macro(sy + 3), z);
    }
}

void cv_stamp_pipes(MacroGrid& g, SubField<CellType>& sm) {
    for (int a = 0; a < kDim; ++a) {
        for (int line : {kVaultY0 - 5, kVaultY1 - 5, kVaultY2 - 5,
                         kVaultY2 + kVaultW + 4}) {
            for (int wz = 2; wz <= 4; ++wz) {
                put_bits(g, sm, a, line, kWalk2Z + 4, wz, kWallY34,
                         mats().pipe_metal);
                put_bits(g, sm, line, a, kWalk2Z + 4, wz, kWallX34,
                         mats().pipe_metal);
            }
        }
    }
}

}

void cryo_vault_declare_rules(World& world, int, const FloorSpec&,
                              std::uint32_t) {
    world.subfields().get_or_create<CellType>(kSubMaterialName);
    world.gravity().global = vec3{0.0f, 0.0f, -9.81f};
    world.gravity().regime = kCryo_vaultGravity;
}

void cryo_vault_apply_rules(World& world, int number, const FloorSpec&,
                            std::uint32_t seed) {
    const CvSeedLayout lay = cv_layout_of(seed, number);
    const CellType waterMat = mats().water;
    const CellType acidMat = mats().acid;
    const CellType gasMat = mats().toxic_gas;

    for (int y = kVaultY0; y < kVaultY2 + kVaultW; ++y) {
        for (int x = kRingX0; x <= kRingX1; ++x) {
            bool inAnyVault = false;
            for (int vi = 0; vi < 3; ++vi)
                if (cv_in_vault(vi, x, y)) inAnyVault = true;
            if (!inAnyVault) continue;
            for (int z = kWalkZ; z <= kWalkZ + 1; ++z) {
                if (!world.grid().mask(x, y, z).empty()) continue;
                for (int sz = 0; sz < kSubDim; sz += 2) {
                    for (int sy = 0; sy < kSubDim; sy += 2) {
                        for (int sx = 0; sx < kSubDim; sx += 2) {
                            put_atom(world, x, y, z, sx, sy, sz, waterMat);
                        }
                    }
                }
            }
        }
    }

    static constexpr int kAcidVats[2][2] = {{44, 20}, {84, 104}};
    for (int vi = 0; vi < 2; ++vi) {
        const int vx = kAcidVats[vi][0];
        const int vy = kAcidVats[vi][1];
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = vx + dx;
                const int y = vy + dy;
                if (!world.grid().mask(x, y, kWalkZ).empty()) continue;
                for (int sz = 0; sz < 4; ++sz) {
                    for (int sy = 0; sy < kSubDim; sy += 2) {
                        for (int sx = 0; sx < kSubDim; sx += 2) {
                            put_atom(world, x, y, kWalkZ, sx, sy, sz, acidMat);
                        }
                    }
                }
            }
        }
    }

    static constexpr int kGasPockets[3][2] = {
        {36, 40}, {92, 40}, {36, 84},
    };
    for (int gi = 0; gi < 3; ++gi) {
        if (gi != lay.collectorSide && gi != lay.labBreach) continue;
        const int gx = kGasPockets[gi][0];
        const int gy = kGasPockets[gi][1];
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int x = gx + dx;
                const int y = gy + dy;
                for (int z = kWalkZ; z <= kWalkZ + 2; ++z) {
                    if (!world.grid().mask(x, y, z).empty()) continue;
                    for (int sz = 0; sz < kSubDim; sz += 3) {
                        for (int sy = 0; sy < kSubDim; sy += 3) {
                            for (int sx = 0; sx < kSubDim; sx += 3) {
                                put_atom(world, x, y, z, sx, sy, sz, gasMat);
                            }
                        }
                    }
                }
            }
        }
    }
}

void generate_cryo_vault_floor(World& world, int number, const FloorSpec&,
                               std::uint32_t seed) {
    const CvSeedLayout lay = cv_layout_of(seed, number);
    MacroGrid& g = world.grid();
    SubField<CellType>& sm =
        world.subfields().get_or_create<CellType>(kSubMaterialName);
    sm.clear();
    if (SubField<StainRGB>* st =
            world.subfields().find<StainRGB>(kStainFieldName))
        st->clear();

    sm.reserve_pages(260000);
    cv_stamp_shell(g, sm);
    cv_stamp_floors(g, sm, lay);
    cv_stamp_vault_walls(g, sm, lay);
    cv_stamp_walkway_rails(g, sm);
    cv_stamp_service_rooms(g, sm);
    cv_stamp_stairwells(g, sm);
    cv_stamp_cryo_collectors(g, sm, lay);
    cv_stamp_service_boxes(g, sm, lay);
    cv_stamp_secret_s1(g, sm, lay);
    cv_stamp_secret_s2(g, sm, lay);
    cv_stamp_pipes(g, sm);
}

std::uint32_t cryo_vault_doorways(int, std::uint32_t, std::vector<Doorway>& out) {
    const SubMask leafY = wall_section(1);
    std::uint32_t n = 0u;
    for (int vi = 0; vi < 3; ++vi) {
        const int y0 = cv_vault_y0(vi);
        out.push_back(Doorway{w8(kRingX0 + 8), w8(y0 - 1), kWalkZ, 2u, 1u, leafY});
        out.push_back(
            Doorway{w8(kRingX0 + 8), w8(y0 + kVaultW), kWalkZ, 2u, 1u, leafY});
        n += 2u;
    }
    out.push_back(Doorway{w8(kCcuX), w8(kCcuY - 6), kWalkZ, 2u, 1u, leafY});
    out.push_back(Doorway{w8(kArmX), w8(kArmY - 5), kWalkZ, 2u, 1u, leafY});
    out.push_back(Doorway{w8(kSanX), w8(kSanY - 5), kWalkZ, 2u, 1u, leafY});
    out.push_back(Doorway{w8(kLab1X), w8(kLabY - kLabH), kWalkZ, 2u, 1u, leafY});
    out.push_back(Doorway{w8(kLab2X), w8(kLabY - kLabH), kWalkZ, 2u, 1u, leafY});
    n += 5u;
    return n;
}

}

