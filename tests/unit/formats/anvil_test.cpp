// Java world (Anvil) reading and Java world -> .mcworld conversion, on the world written
// by nbtlib in tests/data/generate_test_data.py (generate_java_world).

#include "../test_util.hpp"

#include <bridger/convert/pipeline.hpp>
#include <bridger/formats/bedrock/mcworld/bedrock_world.hpp>
#include <bridger/formats/bedrock/mcworld/bedrock_world_reader.hpp>
#include <bridger/formats/bedrock/mcworld/chunk_key.hpp>
#include <bridger/formats/bedrock/mcworld/leveldb_store.hpp>
#include <bridger/formats/java/anvil/anvil_writer.hpp>
#include <bridger/formats/java/anvil/chunk_codec.hpp>
#include <bridger/formats/java/anvil/java_world.hpp>
#include <bridger/formats/java/anvil/region_file.hpp>
#include <bridger/io/nbt/nbt_view.hpp>
#include <bridger/io/zip_archive.hpp>
#include <bridger/translate/mapping_data.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>

using namespace bridger;
using namespace bridger::formats;

namespace {

std::vector<u8> chunk_bytes(const std::string& region, u32 lx, u32 lz) {
    auto r = java::RegionFile::open(test::data_path("javaworld/" + region));
    REQUIRE(r);
    auto c = r->read_chunk(lx, lz);
    REQUIRE(c);
    REQUIRE(c->has_value());
    return **c;
}

java::JavaChunk decode(const std::vector<u8>& bytes) {
    auto c = java::decode_chunk(bytes, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>());
    REQUIRE(c);
    return std::move(*c);
}

std::string block_at(const java::JavaChunk& c, i32 x, i32 world_y, i32 z) {
    const Structure& s = c.column;
    return std::string(s.block_registry().canonical(s.block({x, world_y - c.min_y, z})));
}

} // namespace

TEST_CASE("Region files expose their chunks with every compression type", "[anvil]") {
    auto r = java::RegionFile::open(test::data_path("javaworld/basic/region/r.0.0.mca"));
    REQUIRE(r);
    CHECK(r->region_x() == 0);
    CHECK(r->region_z() == 0);
    CHECK(r->has_chunk(0, 0));  // zlib
    CHECK(r->has_chunk(1, 0));  // gzip
    CHECK(r->has_chunk(2, 0));  // uncompressed
    CHECK(r->has_chunk(0, 1));  // external .mcc
    CHECK_FALSE(r->has_chunk(5, 5));
    for (const auto& [x, z] : {std::pair{0u, 0u}, {1u, 0u}, {2u, 0u}, {0u, 1u}}) {
        const auto c = r->read_chunk(x, z);
        REQUIRE(c);
        REQUIRE(c->has_value());
        const auto chunk = decode(**c);
        CHECK(chunk.pos == ChunkPos{static_cast<i32>(x), static_cast<i32>(z)});
    }
    CHECK_FALSE(java::RegionFile::open(test::data_path("javaworld/basic/level.dat"))); // not a region name
}

TEST_CASE("Chunk sections, biomes and block entities decode", "[anvil]") {
    const auto c = decode(chunk_bytes("basic/region/r.0.0.mca", 0, 0));
    CHECK(c.full);
    CHECK(c.data_version == 5023);
    CHECK(c.min_y == -64);
    CHECK(c.column.size() == Extent{16, 384, 16});
    CHECK(block_at(c, 5, -64, 5) == "minecraft:stone");
    CHECK(block_at(c, 7, 64, 9) == "minecraft:oak_planks");
    CHECK(block_at(c, 0, 65, 3) == "minecraft:glass");
    CHECK(block_at(c, 1, 65, 3) == "minecraft:air");
    CHECK(block_at(c, 3, 70, 5) == "minecraft:chest[facing=north,type=single,waterlogged=false]");
    CHECK(block_at(c, 3, 200, 5) == "minecraft:air");

    const auto biome = [&](i32 x, i32 y, i32 z) {
        const auto b = c.column.biome({x, y - c.min_y, z});
        REQUIRE(b);
        return std::string(c.column.biome_registry().name(*b));
    };
    CHECK(biome(2, 70, 2) == "minecraft:plains");
    CHECK(biome(10, 70, 2) == "minecraft:desert");
    CHECK(biome(10, -60, 2) == "minecraft:plains"); // single-entry palette section

    REQUIRE(c.column.block_entities.size() == 1);
    const BlockEntity& be = c.column.block_entities[0];
    CHECK(be.id == "minecraft:chest");
    CHECK(be.pos == BlockPos{3, 70 + 64, 5});
    const auto doc = io::nbt::NbtDocument::parse(be.data.bytes, be.data.endian);
    REQUIRE(doc);
    CHECK(doc->root().entries().find("Items"));
    CHECK_FALSE(doc->root().entries().find("keepPacked"));
    CHECK_FALSE(doc->root().entries().find("x"));
}

TEST_CASE("Chunks with {id, properties} palettes, partial status and old layouts", "[anvil]") {
    const auto stairs = decode(chunk_bytes("basic/region/r.0.0.mca", 1, 0));
    CHECK(block_at(stairs, 2, 0, 3) == "minecraft:oak_stairs[facing=east,half=bottom,shape=straight,waterlogged=true]");

    const auto partial = decode(chunk_bytes("basic/region/r.0.0.mca", 1, 1));
    CHECK_FALSE(partial.full);

    const auto negative = decode(chunk_bytes("basic/region/r.-1.0.mca", 31, 0));
    CHECK(negative.pos == ChunkPos{-1, 0});
    CHECK(block_at(negative, 0, -16, 0) == "minecraft:emerald_block");

    // Numeric ids (before 1.13) cannot be read without the legacy table.
    const auto old = java::decode_chunk(chunk_bytes("v1_12/region/r.0.0.mca", 0, 0), std::make_shared<BlockStateRegistry>(),
                                        std::make_shared<BiomeRegistry>());
    REQUIRE_FALSE(old);
    CHECK(old.error().code() == ErrorCode::UnsupportedVersion);
}

TEST_CASE("Java 26.4 chunks: status, biomes per block and chunks waiting for them", "[anvil]") {
    const std::string region = "v26_4/dimensions/minecraft/overworld/region/r.0.0.mca";
    const auto biome = [](const java::JavaChunk& c, i32 x) {
        const auto b = c.column.biome({x, 0 - c.min_y, 0});
        REQUIRE(b);
        return std::string(c.column.biome_registry().name(*b));
    };
    const auto saved = decode(chunk_bytes(region, 0, 0));
    CHECK(saved.full);
    CHECK(block_at(saved, 3, 2, 1) == "minecraft:brittle_ice");
    CHECK(biome(saved, 4) == "minecraft:plains"); // the cell starting at x 4 says plains, the block at x 5 says ice caves
    CHECK(biome(saved, 5) == "minecraft:ice_caves");

    // The palette the game writes: {id, properties}, and {"": name} for blocks without properties beside them.
    CHECK(block_at(saved, 3, 18, 1) == "minecraft:oak_log[axis=x]");
    CHECK(block_at(saved, 4, 18, 1) == "minecraft:stone");
    CHECK(block_at(saved, 5, 18, 1) == "minecraft:air");

    // A finished chunk of an older world opened in 26.4 has only the 4x4x4 cells, and its blocks are complete.
    const auto upgraded = decode(chunk_bytes(region, 1, 0));
    CHECK(upgraded.full);
    CHECK(block_at(upgraded, 3, 2, 1) == "minecraft:stone");
    CHECK(biome(upgraded, 7) == "minecraft:plains");
    CHECK(biome(upgraded, 8) == "minecraft:ice_caves");

    CHECK_FALSE(decode(chunk_bytes(region, 2, 0)).full);
    CHECK_FALSE(decode(chunk_bytes(region, 3, 0)).full);
}

TEST_CASE("Chunks are written in the layout of their Java version", "[anvil]") {
    const auto saved = decode(chunk_bytes("v26_4/dimensions/minecraft/overworld/region/r.0.0.mca", 0, 0));
    for (const i32 version : {5023, 5136}) {
        CAPTURE(version);
        const bool block_biomes = version >= java::kBlockBiomesDataVersion;
        const auto bytes = java::encode_chunk(saved.column, saved.pos, saved.min_y, version);
        REQUIRE(bytes);
        const auto doc = io::nbt::NbtDocument::parse(*bytes, Endian::Big);
        REQUIRE(doc);
        const auto root = doc->root().entries();
        CHECK(root.find("status").as_string().has_value() == block_biomes);
        CHECK(root.find("Status").as_string().has_value() == !block_biomes);
        const auto first = root.find("sections").items().at(4).entries(); // y 0
        CHECK(static_cast<bool>(first.find("noise_biomes")) == block_biomes);

        const auto back = decode(*bytes);
        CHECK(back.full);
        CHECK(block_at(back, 3, 2, 1) == "minecraft:brittle_ice");
        const auto biome = [&](i32 x) { return std::string(back.column.biome_registry().name(*back.column.biome({x, -back.min_y, 0}))); };
        CHECK(biome(4) == "minecraft:plains");
        CHECK(biome(5) == (block_biomes ? "minecraft:ice_caves" : "minecraft:plains")); // older versions: per 4x4x4 cell
        CHECK(biome(8) == "minecraft:ice_caves");
    }
}

TEST_CASE("Truncated or corrupted chunks fail cleanly", "[anvil][fuzz]") {
    const std::string region = GENERATE("basic/region/r.0.0.mca", "v26_4/dimensions/minecraft/overworld/region/r.0.0.mca");
    const auto bytes = chunk_bytes(region, 0, 0);
    for (usize n = 0; n < bytes.size(); n += 7) {
        const std::vector<u8> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n));
        (void)java::decode_chunk(cut, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>());
    }
    for (usize i = 0; i < bytes.size(); i += 13) {
        std::vector<u8> flipped = bytes;
        flipped[i] ^= 0x5A;
        (void)java::decode_chunk(flipped, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>());
    }
}

TEST_CASE("Java level.dat and world folders are read", "[anvil]") {
    const auto w = java::open_java_world(test::data_path("javaworld/basic"));
    REQUIRE(w);
    CHECK(w->level.level_name == "Bridger Test World");
    CHECK(w->level.data_version == 5023);
    CHECK(w->level.version_name == "26.3");
    CHECK(w->level.seed == 12345);
    CHECK(w->level.spawn == BlockPos{8, 70, 8});
    CHECK(w->overworld_regions.size() == 2);
    CHECK(w->has_nether);
    CHECK_FALSE(w->has_end);
    // The level.dat path itself is accepted too.
    CHECK(java::open_java_world(test::data_path("javaworld/basic/level.dat")));
    CHECK_FALSE(java::open_java_world(test::data_path("schem")));
}

TEST_CASE("Java 26.1+ worlds keep dimensions in dimensions/ and the seed in data/", "[anvil]") {
    const auto w = java::open_java_world(test::data_path("javaworld/modern_layout"));
    REQUIRE(w);
    CHECK(w->modern_layout);
    CHECK(w->level.seed == -987654321);
    REQUIRE(w->overworld_regions.size() == 1);
    CHECK(w->has_end);
    CHECK_FALSE(w->has_nether);

    test::TempDir dir;
    convert::ConvertOptions o;
    o.input = test::data_path("javaworld/modern_layout");
    o.output = dir.path / "modern.mcworld";
    const auto summary = convert::convert(o);
    REQUIRE(summary);
    CHECK(summary->chunks == 2); // the Overworld chunk and the End chunk (dimensions/minecraft/the_end)
}

TEST_CASE("A Java world converts to a valid .mcworld", "[anvil][convert][e2e]") {
    test::TempDir dir;
    convert::ConvertOptions o;
    o.input = test::data_path("javaworld/basic");
    o.output = dir.path / "world.mcworld";
    const auto summary = convert::convert(o);
    REQUIRE(summary);
    CHECK(summary->input_format == FormatId::JavaWorld);
    CHECK(summary->chunks == 6); // Overworld (0,0) (1,0) (2,0) (0,1) (-1,0) ((1,1) is partial) and Nether (0,0)
    CHECK(summary->block_entities == 3); // the chest and the two item frames (Bedrock stores frames as block entities)
    CHECK(summary->report.total(translate::IssueKind::UnmappedBlock) == 0);
    CHECK(summary->report.total(translate::IssueKind::DroppedSecondaryLayer) == 0);
    const auto has_warning = [&](std::string_view needle) {
        return std::any_of(summary->warnings.begin(), summary->warnings.end(),
                           [&](const std::string& w) { return w.find(needle) != std::string::npos; });
    };
    CHECK(has_warning("partially generated"));
    // The Nether's stone platform at y 128..143 is above the Bedrock Nether (y 0..127).
    CHECK(has_warning("4096 blocks of the Nether outside the Bedrock build height (y 0 to 127) were dropped"));

    // Independent checks on the zip: the world validates, and the right keys exist.
    const auto bytes = test::read_file(o.output);
    test::TempDir check;
    bedrock::WorldWriteStats st;
    REQUIRE(bedrock::validate_mcworld(bytes, check.path, &st));
    CHECK(st.chunks == 6);
    auto db = bedrock::LevelDbStore::open(check.path / "db", false);
    REQUIRE(db);
    using bedrock::ChunkTag;
    using bedrock::Dimension;
    const auto has = [&](i32 cx, i32 cz, ChunkTag tag, std::optional<i8> sy = std::nullopt) {
        const auto v = sy ? db->get(bedrock::chunk_key(cx, cz, Dimension::Overworld, tag, *sy))
                          : db->get(bedrock::chunk_key(cx, cz, Dimension::Overworld, tag));
        REQUIRE(v);
        return v->has_value();
    };
    CHECK(has(0, 1, ChunkTag::SubChunkPrefix, i8{1}));   // the externally stored chunk
    CHECK(has(-1, 0, ChunkTag::SubChunkPrefix, i8{-1})); // negative coordinates
    CHECK(has(0, 0, ChunkTag::BlockEntity));
    CHECK_FALSE(has(1, 1, ChunkTag::Version)); // partial chunk left to the game
    CHECK_FALSE(has(0, 0, ChunkTag::SubChunkPrefix, i8{19})); // all-air section not written

    // Waterlogged stairs: water on layer 2.
    const auto sub = db->get(bedrock::chunk_key(1, 0, Dimension::Overworld, ChunkTag::SubChunkPrefix, i8{0}));
    REQUIRE(sub);
    REQUIRE(sub->has_value());
    const auto decoded = bedrock::decode_subchunk(**sub);
    REQUIRE(decoded);
    CHECK(decoded->layers.size() == 2);

    // Converting again without --overwrite is refused; the input is never touched.
    CHECK_FALSE(convert::convert(o));
}

TEST_CASE("World conversion output does not depend on the thread count", "[anvil][convert][determinism]") {
    // Compared after decoding: every LevelDB key and value (LevelDB's own file layout may differ).
    test::TempDir dir;
    const auto convert_with = [&](usize threads) {
        convert::ConvertOptions o;
        o.input = test::data_path("javaworld/basic");
        o.output = dir.path / ("t" + std::to_string(threads) + ".mcworld");
        o.threads = threads;
        const auto summary = convert::convert(o);
        REQUIRE(summary);
        const std::filesystem::path unpacked = dir.path / ("u" + std::to_string(threads));
        std::filesystem::create_directories(unpacked);
        REQUIRE(bedrock::validate_mcworld(test::read_file(o.output), unpacked));
        auto db = bedrock::LevelDbStore::open(unpacked / "db", false);
        REQUIRE(db);
        std::vector<std::pair<std::string, std::vector<u8>>> kv;
        REQUIRE(db->for_each([&](std::string_view k, std::span<const u8> v) {
            kv.emplace_back(std::string(k), std::vector<u8>(v.begin(), v.end()));
        }));
        return std::pair{kv, summary->report.total()};
    };
    const auto one = convert_with(1);
    const auto many = convert_with(8);
    CHECK(one.first.size() > 10);
    CHECK(one.first == many.first);
    CHECK(one.second == many.second);
}

TEST_CASE("An Alpha world (before Beta 1.3) is refused with a clear message", "[anvil][convert][old]") {
    const auto w = java::open_java_world(test::data_path("javaworld/alpha"));
    REQUIRE_FALSE(w);
    CHECK(w.error().code() == ErrorCode::UnsupportedVersion);
    test::TempDir dir;
    convert::ConvertOptions o;
    o.input = test::data_path("javaworld/alpha");
    o.output = dir.path / "old.mcworld";
    REQUIRE_FALSE(convert::convert(o));
    CHECK_FALSE(std::filesystem::exists(o.output));
}

namespace {

java::JavaChunk decode_old(const std::vector<u8>& bytes) {
    static const translate::MappingData* m = *translate::MappingData::embedded();
    static const java::LegacyTables legacy = convert::legacy_tables(*m);
    auto c = java::decode_chunk(bytes, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>(), {}, &legacy);
    REQUIRE(c);
    return std::move(*c);
}

std::string biome_at(const java::JavaChunk& c, i32 x, i32 world_y, i32 z) {
    const auto b = c.column.biome({x, world_y - c.min_y, z});
    return b ? std::string(c.column.biome_registry().name(*b)) : std::string("<none>");
}

const BlockEntity* be_at(const java::JavaChunk& c, BlockPos p) {
    for (const BlockEntity& be : c.column.block_entities)
        if (be.pos == p) return &be;
    return nullptr;
}

bool has_warning(const java::JavaChunk& c, std::string_view text) {
    return std::any_of(c.warnings.begin(), c.warnings.end(), [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

} // namespace

TEST_CASE("1.13 - 1.17 chunks: both palette packings, old names and numeric biomes", "[anvil][old]") {
    const auto c116 = decode_old(chunk_bytes("v1_16/region/r.0.0.mca", 0, 0));
    CHECK(c116.full);
    CHECK(c116.min_y == 0);
    CHECK(block_at(c116, 0, 0, 0) == "minecraft:stone");
    CHECK(block_at(c116, 2, 2, 2) == "minecraft:short_grass");
    CHECK(block_at(c116, 4, 2, 4) == "minecraft:cobblestone_wall[east=low,north=none,south=none,up=true,waterlogged=false,west=none]");
    CHECK(block_at(c116, 8, 2, 8) == "minecraft:dirt_path");
    CHECK(block_at(c116, 12, 3, 0) == "minecraft:gold_block"); // last palette entry: every 5-bit index decoded
    CHECK(biome_at(c116, 0, 0, 0) == "minecraft:windswept_hills");
    CHECK(biome_at(c116, 12, 200, 0) == "minecraft:desert"); // desert_hills, merged in 1.18
    CHECK(has_warning(c116, "merged"));
    REQUIRE(be_at(c116, {6, 2, 6}));

    const auto c113 = decode_old(chunk_bytes("v1_16/region/r.0.0.mca", 1, 0));
    CHECK(c113.pos == ChunkPos{1, 0});
    CHECK(c113.full); // "postprocessed"
    CHECK(block_at(c113, 1, 1, 1) == "minecraft:oak_sign[rotation=4,waterlogged=false]");
    CHECK(block_at(c113, 3, 1, 3) == "minecraft:smooth_stone_slab[type=bottom,waterlogged=false]");
    CHECK(block_at(c113, 5, 1, 5) == "minecraft:water_cauldron[level=2]");
    CHECK(block_at(c113, 7, 1, 7) == "minecraft:oak_wall_sign[facing=north,waterlogged=false]");
    CHECK(block_at(c113, 12, 2, 0) == "minecraft:gold_block"); // spanning packing
    CHECK(block_at(c113, 0, 2, 0) == "minecraft:oak_planks");
    CHECK(biome_at(c113, 5, 30, 5) == "minecraft:snowy_plains");

    CHECK_FALSE(decode_old(chunk_bytes("v1_16/region/r.0.0.mca", 2, 0)).full);
}

TEST_CASE("1.2 - 1.12 chunks: numeric ids and the states 1.13 moved", "[anvil][old]") {
    const auto c = decode_old(chunk_bytes("v1_12/region/r.0.0.mca", 0, 0));
    CHECK(c.full);
    CHECK(block_at(c, 0, 0, 0) == "minecraft:stone");
    CHECK(block_at(c, 1, 1, 1) == "minecraft:red_wool");
    CHECK(block_at(c, 3, 1, 3) == "minecraft:oak_door[facing=south,half=lower,hinge=right,open=false,powered=false]");
    CHECK(block_at(c, 3, 2, 3) == "minecraft:oak_door[facing=south,half=upper,hinge=right,open=false,powered=false]");
    CHECK(block_at(c, 5, 2, 5) == "minecraft:rose_bush[half=upper]");
    CHECK(block_at(c, 7, 1, 7) == "minecraft:blue_bed[facing=south,occupied=false,part=foot]");
    CHECK(block_at(c, 9, 1, 9) == "minecraft:potted_allium");
    CHECK(block_at(c, 11, 1, 11) == "minecraft:creeper_head[powered=false,rotation=6]");
    CHECK(block_at(c, 13, 1, 13) == "minecraft:red_banner[rotation=0]");
    CHECK(block_at(c, 2, 1, 9) == "minecraft:note_block[instrument=harp,note=12,powered=false]");
    CHECK(biome_at(c, 0, 0, 0) == "minecraft:desert");
    CHECK(biome_at(c, 5, 0, 5) == "minecraft:forest");
    // Flower pots and note blocks have no block entity since 1.13; old ids are namespaced.
    CHECK_FALSE(be_at(c, {9, 1, 9}));
    CHECK_FALSE(be_at(c, {2, 1, 9}));
    const BlockEntity* chest = be_at(c, {4, 1, 9});
    REQUIRE(chest);
    CHECK(chest->id == "minecraft:chest");
    const auto doc = io::nbt::NbtDocument::parse(chest->data.bytes, chest->data.endian);
    REQUIRE(doc);
    const auto item = doc->root().entries().find("Items").items().at(0).entries();
    CHECK(item.find("id").as_string() == "minecraft:diamond");
    CHECK(item.find("count").as_int() == 5);
    // Entities kept in the chunk before 1.17 are read ("Pig" is the pre-1.11 id), column-local.
    REQUIRE(c.column.entities.size() == 1);
    CHECK(c.column.entities[0].id == "minecraft:pig");

    CHECK_FALSE(decode_old(chunk_bytes("v1_12/region/r.0.0.mca", 1, 0)).full); // TerrainPopulated 0
}

TEST_CASE("McRegion worlds (Beta 1.3 - 1.1) read their 128-high columns", "[anvil][old]") {
    const auto w = java::open_java_world(test::data_path("javaworld/mcregion"));
    REQUIRE(w);
    REQUIRE(w->overworld_regions.size() == 1);
    CHECK(w->level.seed == 42);
    const auto c = decode_old(chunk_bytes("mcregion/region/r.-1.0.mcr", 31, 2));
    CHECK(c.pos == ChunkPos{-1, 2});
    CHECK(c.column.size().y == 128);
    CHECK(block_at(c, 0, 3, 0) == "minecraft:stone");
    CHECK(block_at(c, 2, 64, 3) == "minecraft:oak_planks");
    CHECK(block_at(c, 2, 65, 3) == "minecraft:yellow_wool");
    CHECK(block_at(c, 15, 127, 15) == "minecraft:glowstone");
    CHECK(block_at(c, 0, 4, 0) == "minecraft:air");

    // A 1.2+ world that still has its old .mcr files reads only the .mca ones.
    const auto w12 = java::open_java_world(test::data_path("javaworld/v1_12"));
    REQUIRE(w12);
    REQUIRE(w12->overworld_regions.size() == 1);
    CHECK(w12->overworld_regions[0].extension() == ".mca");
}

TEST_CASE("Old Java worlds convert to Bedrock", "[anvil][convert][old]") {
    for (const char* name : {"v1_16", "v1_12", "mcregion"}) {
        INFO(name);
        test::TempDir dir;
        convert::ConvertOptions o;
        o.input = test::data_path(std::string("javaworld/") + name);
        o.output = dir.path / "out.mcworld";
        const auto summary = convert::convert(o);
        REQUIRE(summary);
        CHECK(std::filesystem::exists(o.output));
        CHECK(summary->blocks > 0);
    }
}

TEST_CASE("A chunk whose yPos does not fit a section byte is refused", "[anvil][fuzz]") {
    // Found by fuzz_anvil_chunk: yPos -65526 decoded, but could not be written back.
    const auto bytes = test::read_file(test::data_path("javaworld/fuzz_ypos_out_of_range.nbt"));
    const auto c = java::decode_chunk(bytes, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>());
    REQUIRE_FALSE(c);
    CHECK(c.error().code() == ErrorCode::Malformed);
}

TEST_CASE("The Nether and the End convert in both directions", "[anvil][convert][dimensions]") {
    test::TempDir dir;
    using bedrock::Dimension;
    const translate::MappingData& m = **translate::MappingData::embedded();
    const auto run = [](const std::filesystem::path& in, const std::filesystem::path& out) {
        convert::ConvertOptions o;
        o.input = in;
        o.output = out;
        return convert::convert(o);
    };
    // Java (DIM-1) -> Bedrock: the Nether chunk is stored under dimension 1 with subchunks 0..7 only.
    REQUIRE(run(test::data_path("javaworld/basic"), dir.path / "nether.mcworld"));
    {
        test::TempDir work;
        const auto r = bedrock::BedrockWorldReader::open_path(dir.path / "nether.mcworld", work.path);
        REQUIRE(r);
        REQUIRE(r->chunks(Dimension::Nether).size() == 1);
        CHECK(r->chunks(Dimension::End).empty());
        const auto lookup = convert::bedrock_state_lookup(m);
        const auto air = m.find_bedrock("minecraft:air", {});
        const auto col = r->read_column({0, 0}, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>(),
                                        m.bedrock_block_version(), lookup, *air, 8, Dimension::Nether);
        REQUIRE(col);
        CHECK(col->min_y == 0);
        CHECK(col->column.size().y == 128);
        const auto name = [&](u32 x, u32 y, u32 z) {
            return m.bedrock(col->column.block({static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z)})).name;
        };
        CHECK(name(0, 0, 0) == "minecraft:netherrack");
        CHECK(name(8, 64, 8) == "minecraft:glowstone");
    }
    // ... and back to Java: DIM-1 in the 26.3 layout (dimensions/minecraft/the_nether), chunk from y 0.
    REQUIRE(run(dir.path / "nether.mcworld", dir.path / "nether_java"));
    const auto back = formats::java::open_java_world(dir.path / "nether_java");
    REQUIRE(back);
    REQUIRE(back->nether_regions.size() == 1);
    CHECK(back->nether_regions[0].parent_path().parent_path().filename() == "the_nether");
    // The End (26.1+ layout) -> Bedrock dimension 2.
    REQUIRE(run(test::data_path("javaworld/modern_layout"), dir.path / "end.mcworld"));
    test::TempDir work;
    const auto end = bedrock::BedrockWorldReader::open_path(dir.path / "end.mcworld", work.path);
    REQUIRE(end);
    CHECK(end->chunks(Dimension::End).size() == 1);
}

TEST_CASE("Item frames and paintings convert in both directions; other entities are reported", "[anvil][convert][entities]") {
    test::TempDir dir;
    using bedrock::Dimension;
    const translate::MappingData& m = **translate::MappingData::embedded();
    const auto run = [](const std::filesystem::path& in, const std::filesystem::path& out, const char* version = "") {
        convert::ConvertOptions o;
        o.input = in;
        o.output = out;
        o.target_version = version;
        return convert::convert(o);
    };
    // Java (entities/r.0.0.mca) -> Bedrock: frames become frame blocks with ItemFrame block entities, the painting an
    // actor; the pig is reported.
    const auto to_bedrock = run(test::data_path("javaworld/basic"), dir.path / "e.mcworld");
    REQUIRE(to_bedrock);
    const auto* unmapped = to_bedrock->report.issues(translate::IssueKind::UnmappedEntity);
    REQUIRE(unmapped);
    CHECK(unmapped->size() == 1);
    CHECK(unmapped->contains("minecraft:pig"));
    {
        test::TempDir work;
        const auto r = bedrock::BedrockWorldReader::open_path(dir.path / "e.mcworld", work.path);
        REQUIRE(r);
        const auto lookup = convert::bedrock_state_lookup(m);
        const auto air = m.find_bedrock("minecraft:air", {});
        const auto col = r->read_column({0, 0}, std::make_shared<BlockStateRegistry>(), std::make_shared<BiomeRegistry>(),
                                        m.bedrock_block_version(), lookup, *air, 1);
        REQUIRE(col);
        const BlockPos frame_at{5, 70 - col->min_y, 5};
        const translate::BedrockState& frame = m.bedrock(col->column.block(frame_at));
        CHECK(frame.name == "minecraft:frame");
        bool facing_south = false;
        for (const auto& p : frame.properties) facing_south |= p.key == "facing_direction" && p.int_value == 3;
        CHECK(facing_south);
        CHECK(m.bedrock(col->column.block({7, 65 - col->min_y, 7})).name == "minecraft:glow_frame");
        const BlockEntity* be = nullptr;
        for (const BlockEntity& b : col->column.block_entities)
            if (b.pos == frame_at) be = &b;
        REQUIRE(be);
        CHECK(be->id == "ItemFrame");
        const auto doc = io::nbt::NbtDocument::parse(be->data.bytes, be->data.endian);
        REQUIRE(doc);
        CHECK(doc->root().entries().find("Item").entries().find("Name").as_string() == "minecraft:diamond");
        CHECK(doc->root().entries().find("ItemRotation").as_float() == 90.0f);
        REQUIRE(col->column.entities.size() == 1);
        const Entity& painting = col->column.entities[0];
        CHECK(painting.id == "minecraft:painting");
        const auto pd = io::nbt::NbtDocument::parse(painting.data.bytes, painting.data.endian);
        REQUIRE(pd);
        CHECK(pd->root().entries().find("Motif").as_string() == "Kebab");
        CHECK(pd->root().entries().find("Direction").as_byte() == i8{2});
    }
    // ... and back to Java: the frames are entities again with their tile, facing and item; Java 1.20.1 uses TileX/Y/Z.
    for (const auto& [version, tile_key] : {std::pair{"", "block_pos"}, std::pair{"1.20.1", "TileX"}}) {
        INFO(version);
        const auto out = dir.path / (std::string("java_") + (*version ? "old" : "new"));
        REQUIRE(run(dir.path / "e.mcworld", out, version));
        const auto world = formats::java::open_java_world(out);
        REQUIRE(world);
        const std::filesystem::path entities = (world->modern_layout ? out / "dimensions" / "minecraft" / "overworld" : out) / "entities" / "r.0.0.mca";
        const auto region = formats::java::RegionFile::open(entities);
        REQUIRE(region);
        const auto raw = region->read_chunk(0, 0);
        REQUIRE(raw);
        REQUIRE(*raw);
        const auto doc = io::nbt::NbtDocument::parse(**raw, Endian::Big);
        REQUIRE(doc);
        usize frames = 0, paintings = 0;
        for (const auto e : doc->root().entries().find("Entities").items()) {
            const auto c = e.entries();
            CHECK(c.find(tile_key));
            const auto id = c.find("id").as_string();
            if (id == "minecraft:item_frame") {
                ++frames;
                CHECK(c.find("Facing").as_byte() == i8{3});
                CHECK(c.find("Item").entries().find("id").as_string() == "minecraft:diamond");
                CHECK(c.find("ItemRotation").as_byte() == i8{2});
            }
            if (id == "minecraft:painting") {
                ++paintings;
                CHECK(c.find("variant").as_string() == "minecraft:kebab");
            }
        }
        CHECK(frames == 1);
        CHECK(paintings == 1);
    }
}

TEST_CASE("The single-player player converts in both directions", "[anvil][convert][player]") {
    test::TempDir dir;
    const auto run = [](const std::filesystem::path& in, const std::filesystem::path& out, const char* version = "") {
        convert::ConvertOptions o;
        o.input = in;
        o.output = out;
        o.target_version = version;
        return convert::convert(o);
    };
    const auto to_bedrock = run(test::data_path("javaworld/basic"), dir.path / "p.mcworld");
    REQUIRE(to_bedrock);
    // Ender chest and experience are not converted (as in Chunker): reported.
    const auto* lossy = to_bedrock->report.issues(translate::IssueKind::LossyBlock);
    REQUIRE(lossy);
    CHECK(lossy->contains("player EnderItems not converted"));
    CHECK(lossy->contains("player XpLevel not converted"));
    {
        test::TempDir work;
        const auto r = bedrock::BedrockWorldReader::open_path(dir.path / "p.mcworld", work.path);
        REQUIRE(r);
        REQUIRE(r->level().local_player);
        const auto doc = io::nbt::NbtDocument::parse(*r->level().local_player, Endian::Little);
        REQUIRE(doc);
        const auto c = doc->root().entries();
        CHECK(c.find("Pos").items().at(1).as_float() == 65.0f + 1.62001f); // Bedrock stores the eye position
        CHECK(c.find("PlayerGameMode").as_int() == 1);
        CHECK(c.find("DimensionId").as_int() == 0);
        CHECK(c.find("Inventory").items().size() == 2);
        CHECK(c.find("Armor").items().at(0).entries().find("Name").as_string() == "minecraft:diamond_helmet"); // head first
    }
    for (const auto& [version, helmet_in_equipment] : {std::pair{"", true}, std::pair{"1.20.1", false}}) {
        INFO(version);
        const auto out = dir.path / (std::string("p_") + (helmet_in_equipment ? "new" : "old"));
        REQUIRE(run(dir.path / "p.mcworld", out, version));
        const auto world = formats::java::open_java_world(out);
        REQUIRE(world);
        REQUIRE(world->level.player);
        const auto doc = io::nbt::NbtDocument::parse(world->level.player->bytes, world->level.player->endian);
        REQUIRE(doc);
        const auto p = doc->root().entries();
        CHECK(p.find("Dimension").as_string() == "minecraft:overworld");
        CHECK(p.find("playerGameType").as_int() == 1);
        bool helmet = false;
        if (helmet_in_equipment) {
            helmet = p.find("equipment").entries().find("head").entries().find("id").as_string() == "minecraft:diamond_helmet";
        } else {
            for (const auto it : p.find("Inventory").items())
                helmet |= it.entries().find("Slot").as_byte() == i8{103} &&
                          it.entries().find("id").as_string() == "minecraft:diamond_helmet";
        }
        CHECK(helmet);
    }
}
