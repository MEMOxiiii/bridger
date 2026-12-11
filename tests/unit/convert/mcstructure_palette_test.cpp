// Reading .mcstructure palettes that are not spelled exactly like the game's own (made or edited by other tools):
// known blocks must never become air, and what cannot be read must be in the report (GitHub issue #2).

#include "../test_util.hpp"

#include <bridger/convert/pipeline.hpp>
#include <bridger/formats/structure_file.hpp>
#include <bridger/io/nbt/nbt_writer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>

using namespace bridger;
using io::nbt::NbtWriter;
using io::nbt::TagType;
using translate::IssueKind;

namespace {

constexpr i32 kV1_16_100 = (1 << 24) | (16 << 16) | (100 << 8);
constexpr i32 kV1_21_60 = (1 << 24) | (21 << 16) | (60 << 8) | 33;

struct Entry {
    std::string name;
    std::function<void(NbtWriter&)> states = [](NbtWriter&) {}; // null: no "states" compound
    std::optional<i16> val = std::nullopt;
    std::optional<i32> version = kV1_21_60;
};

// A row of blocks along x, one palette entry each.
std::vector<u8> structure_of(const std::vector<Entry>& entries) {
    const i32 n = static_cast<i32>(entries.size());
    NbtWriter w(Endian::Little);
    w.begin_root_compound();
    w.write_int("format_version", 1);
    w.begin_list("size", TagType::Int, 3);
    for (const i32 v : {n, 1, 1}) w.write_int({}, v);
    w.end_list();
    w.begin_compound("structure");
    w.begin_list("block_indices", TagType::List, 2);
    for (const bool first : {true, false}) {
        w.begin_list({}, TagType::Int, entries.size());
        for (i32 i = 0; i < n; ++i) w.write_int({}, first ? i : -1);
        w.end_list();
    }
    w.end_list();
    w.begin_compound("palette");
    w.begin_compound("default");
    w.begin_list("block_palette", TagType::Compound, entries.size());
    for (const Entry& e : entries) {
        w.begin_compound({});
        w.write_string("name", e.name);
        if (e.states) {
            w.begin_compound("states");
            e.states(w);
            w.end_compound();
        }
        if (e.val) w.write_short("val", *e.val);
        if (e.version) w.write_int("version", *e.version);
        w.end_compound();
    }
    w.end_list();
    w.end_compound();
    w.end_compound();
    w.end_compound();
    w.end_compound();
    return std::move(w).finish().value();
}

struct Converted {
    std::vector<std::string> blocks; // along x
    convert::ConvertSummary summary;
    std::string json;
};

Converted to_java(const std::vector<Entry>& entries) {
    const test::TempDir dir;
    convert::ConvertOptions o;
    o.input = dir.path / "in.mcstructure";
    o.output = dir.path / "out.nbt";
    test::write_file(o.input, structure_of(entries));
    auto summary = convert::convert(o);
    REQUIRE(summary);
    const auto bytes = test::read_file(o.output);
    const auto file = formats::read_java_structure(bytes, formats::FormatId::StructureNbt, std::make_shared<BlockStateRegistry>(),
                                                   std::make_shared<BiomeRegistry>());
    REQUIRE(file);
    Converted c{{}, std::move(*summary), {}};
    for (i32 x = 0; x < static_cast<i32>(entries.size()); ++x)
        c.blocks.push_back(file->structure.block_registry().get(file->structure.block({x, 0, 0})).to_string());
    c.json = convert::summary_to_json(c.summary, o);
    return c;
}

const std::function<void(NbtWriter&)> kNoStates;

} // namespace

TEST_CASE("Obsidian and ancient debris survive every palette spelling", "[convert][mcstructure]") {
    for (const char* name : {"minecraft:obsidian", "minecraft:ancient_debris", "minecraft:crying_obsidian", "minecraft:netherrack"}) {
        CAPTURE(name);
        for (const auto version : {std::optional<i32>(kV1_16_100), std::optional<i32>(kV1_21_60), std::optional<i32>()}) {
            const auto c = to_java({{name, [](NbtWriter&) {}, std::nullopt, version},
                                    {name, [](NbtWriter&) {}, i16{0}, version},
                                    {name, kNoStates, i16{0}, version},
                                    {name, kNoStates, std::nullopt, version}});
            for (const auto& b : c.blocks) CHECK(b == name);
            CHECK(c.summary.report.exact());
            CHECK(c.summary.warnings.empty());
        }
    }
}

TEST_CASE("An entry's states decide over its old data value", "[convert][mcstructure]") {
    const auto axis_x = [](NbtWriter& w) { w.write_string("pillar_axis", "x"); };
    const auto c = to_java({{"minecraft:deepslate", axis_x, i16{0}, kV1_21_60}, {"minecraft:oak_log", axis_x, i16{0}, kV1_21_60}});
    CHECK(c.blocks == std::vector<std::string>{"minecraft:deepslate[axis=x]", "minecraft:oak_log[axis=x]"});
    CHECK(c.summary.report.exact());
}

TEST_CASE("Data values still read in entries without usable states", "[convert][mcstructure]") {
    const auto c = to_java({{"minecraft:stone", kNoStates, i16{1}, std::nullopt},
                            {"minecraft:wool", kNoStates, i16{14}, std::nullopt},
                            {"minecraft:wool", [](NbtWriter&) {}, i16{14}, std::nullopt}});
    CHECK(c.blocks == std::vector<std::string>{"minecraft:granite", "minecraft:red_wool", "minecraft:red_wool"});
}

TEST_CASE("An unknown state of a known block becomes its closest state and is reported", "[convert][mcstructure]") {
    const auto c = to_java({{"minecraft:obsidian", [](NbtWriter& w) { w.write_byte("made_up", 1); }},
                            {"minecraft:oak_log", [](NbtWriter& w) { w.write_string("pillar_axis", "z"); w.write_int("made_up", 3); }}});
    CHECK(c.blocks == std::vector<std::string>{"minecraft:obsidian", "minecraft:oak_log[axis=z]"});
    CHECK(c.summary.report.total(IssueKind::LossyBlock) == 2);
    CHECK_FALSE(c.summary.report.exact());
}

TEST_CASE("An unknown block is in the report with its count and positions", "[convert][mcstructure]") {
    const auto c = to_java({{"minecraft:stone", [](NbtWriter&) {}}, {"addon:thing", [](NbtWriter&) {}}, {"addon:thing", [](NbtWriter&) {}}});
    CHECK(c.blocks[1] == "minecraft:air");
    CHECK(c.summary.report.total(IssueKind::UnmappedBlock) == 2);
    const auto* issues = c.summary.report.issues(IssueKind::UnmappedBlock);
    REQUIRE(issues);
    REQUIRE(issues->size() == 1);
    CHECK(issues->begin()->first.starts_with("addon:thing"));
    CHECK(issues->begin()->second.examples.size() == 2);
    CHECK(c.json.find("\"blocks_exact\": false") != std::string::npos);
}
