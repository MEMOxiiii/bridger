#pragma once

// Bedrock structure files (.mcstructure), docs/formats/mcstructure.md.
// Uncompressed little-endian NBT; two block layers sharing one palette; index order
// (x * size_y + y) * size_z + z (z fastest).

#include <bridger/core/result.hpp>
#include <bridger/core/structure.hpp>
#include <bridger/formats/bedrock/mcworld/subchunk_codec.hpp>
#include <bridger/io/nbt/nbt_view.hpp>
#include <bridger/io/nbt/tag.hpp>

#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bridger::formats::bedrock {

// Writes a Bedrock structure (block layers hold Bedrock state ids resolvable by
// `state_nbt`; block entities hold Bedrock NBT without positions).
[[nodiscard]] Result<std::vector<u8>> write_mcstructure(const Structure& structure, u32 air_state,
                                                        const StateNbtFn& state_nbt);

// A palette entry resolved to a Bedrock state id. `approximate`: the block is known but not this state of it, so this
// is the closest one (reported as lossy).
struct ResolvedState {
    u32 id = 0;
    bool approximate = false;
    ResolvedState(u32 state, bool approx = false) noexcept : id(state), approximate(approx) {} // NOLINT: implicit on purpose
};

// Resolves a palette entry {name, states, version} to a Bedrock state, or nullopt (an unknown block).
using StateLookupFn = std::function<std::optional<ResolvedState>(io::nbt::NbtCompoundView entry)>;

// Blocks of a palette entry that could not be resolved exactly.
struct PaletteIssue {
    static constexpr usize kMaxExamples = 8;
    u64 count = 0;
    std::vector<BlockPos> examples; // the first few positions
};

struct McStructureFile {
    Structure structure;
    std::vector<std::string> warnings; // structure void, extra layers
    std::map<std::string, PaletteIssue> unknown_blocks;     // by block name: read as air
    std::map<std::string, PaletteIssue> approximate_blocks; // by block name: read as the block's closest state
    std::array<i32, 3> world_origin{0, 0, 0};
    i32 block_version = 0; // highest palette entry "version" (packed major.minor.patch.revision); 0: none
};

struct McStructureReadOptions {
    io::nbt::NbtLimits nbt{};
    u64 max_volume = u64{1} << 31;
};

[[nodiscard]] Result<McStructureFile> read_mcstructure(std::span<const u8> bytes,
                                                       std::shared_ptr<BlockStateRegistry> blocks,
                                                       std::shared_ptr<BiomeRegistry> biomes, u32 bedrock_data_version,
                                                       const StateLookupFn& lookup, u32 air_state,
                                                       const McStructureReadOptions& options = {});

} // namespace bridger::formats::bedrock
