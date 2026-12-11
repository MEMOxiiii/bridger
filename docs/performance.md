# Performance

**Rule:** no number appears here, or in the README, unless it was measured, with the machine and command stated.

## How to measure

1. Build Release: `cmake --preset msvc-release && cmake --build --preset msvc-release`.
2. Close other heavy programs and plug in laptops (power plan "Best performance").
3. Run `build\msvc-release\bin\bridger_bench_<area>.exe --benchmark_repetitions=5 --benchmark_report_aggregates_only=true`.
4. Record the median here with the date, commit hash and machine.

## Benchmarks

| Area | Executable | Measures | Status |
|---|---|---|---|
| I/O primitives | `bridger_bench_io` | varint decode (items/s, MB/s), BE loads (MB/s) | harness only (Phase 0) |
| NBT | `bridger_bench_nbt` | parse / walk / materialize / write MB/s, gzip decompress | **baseline recorded** |
| Sponge `.schem` | `bridger_bench_schem` | end-to-end read, blocks/s | **baseline recorded** |
| Java chunks | `bridger_bench_anvil` | chunk decode, decode + translate + encode + store (chunks/s) | **baseline recorded** |
| Translation | `bridger_bench_translate` | sections/s, both directions | **baseline recorded** |
| Viewer meshing + GPU frame | `bridger_bench_render` | bake + mesh blocks/s, dense-section worst case, offscreen frame time | **baseline recorded** |
| End-to-end | `bridger_bench_e2e` | `.schem` → `.mcworld` on disk, incl. validation | **baseline recorded** |
| Viewer | `bridger-gui.exe` log (`time to first frame`, `render distance loaded`) and HUD (FPS) | time to first frame, world streaming, FPS | **baseline recorded** |

## Baselines

Phase 0 only proves the harness runs. These numbers come from a first, unoptimized varint implementation. They
are a reference point, **not targets**. Targets are set once real code exists (Phase 1 onward).

**Machine A:** Intel Core i7-13620H (16 threads, 24 MiB L3), 32 GB RAM, Windows 11 Pro 26200, MSVC 19.43
(VS 17.13), `msvc-release`. Command:
`bridger_bench_io.exe --benchmark_repetitions=3 --benchmark_report_aggregates_only=true` (medians shown).

| Date | Commit | Machine | Benchmark | Result |
|---|---|---|---|---|
| 2026-10-11 | Phase 0 | A | `BM_DecodeVarint32/4096/100` (1-byte varints) | 51.5 M items/s, 49 MiB/s |
| 2026-10-11 | Phase 0 | A | `BM_DecodeVarint32/4096/5000` (mostly 2-byte) | 47.9 M items/s, 90 MiB/s |
| 2026-10-11 | Phase 0 | A | `BM_DecodeVarint32/1048576/5000` | 50.7 M items/s, 95 MiB/s |
| 2026-10-11 | Phase 0 | A | `BM_LoadBigEndianU64` (64 KiB) | 16.9 GiB/s |

Note: `BM_DecodeVarint32` goes through `Result<>` once per value. The Sponge reader uses an inline bulk decoder
instead (see `BM_SchemRead` below).

### Phase 1–2 baselines (2026-10-11, Machine A, `msvc-release`)

Synthetic inputs built inside the benchmarks: the NBT document is ~9.8 MB (20,000 block-entity compounds with
item lists, a 4 MB byte array, a 512 KB long array); the schematic is v3, 256 × 128 × 256 = 8.4 M blocks, with
a 64-entry palette. Medians of 3 repetitions.

| Benchmark | What it measures | Result |
|---|---|---|
| `BM_NbtParse/0` | full validation, big-endian (zero-copy) | 1.37 GiB/s |
| `BM_NbtParse/1` | full validation, little-endian | 1.29 GiB/s |
| `BM_NbtParseAndWalk` | validate + visit every block entity's `Pos` | 1.08 GiB/s |
| `BM_NbtMaterialize` | owning tree from a parsed document | 182 MiB/s |
| `BM_NbtWrite` | owning tree → bytes | 523 MiB/s |
| `BM_GzipDecompress` | libdeflate gzip, decompressed bytes | 613 MiB/s |
| `BM_SchemRead/1` | `.schem` gzip file → IR structure | 54.7 ms = 155 M blocks/s |
| `BM_SchemRead/0` | same, raw NBT (no gzip) | 39.4 ms = 217 M blocks/s |

Observations, not yet acted on: materializing is ~7× slower than validating (one heap allocation per tag);
readers should keep using views. Gzip accounts for ~30% of `.schem` read time.

### Phase 3–4 baselines (2026-10-12, Machine A, `msvc-release`)

| Benchmark | What it measures | Result |
|---|---|---|
| `BM_TranslateStructure` | Java → Bedrock translation of 256 × 128 × 256 (8.4 M blocks, 24 states, some waterlogged) | 34.4 ms = 60.7 k sections/s |
| `BM_SchemToMcworld` | 128 × 64 × 128 `.schem` file → `.mcworld` file: read, translate, LevelDB, zip, validation re-read, atomic move | 353 ms (1 M blocks) |

Real file (not a benchmark, one run): `AraluenBW1.21Solo.schem`, 405 × 140 × 405, converted in 2.7 s wall time.
Single-threaded everywhere so far; the pipeline has not been parallelized (performance plan §4).

### Phase 5 baselines (2026-10-12, Machine A, `msvc-release`)

`bridger_bench_anvil` uses a synthetic 1.18+ chunk: 24 sections, 12 real block states, two biomes (one run):

| Benchmark | What it measures | Result |
|---|---|---|
| `BM_ChunkDecode` | chunk NBT → IR column | 0.98 ms = 1.06 k chunks/s |
| `BM_ChunkDecodeTranslateWrite` | decode + translate + encode + LevelDB put, one thread | 2.54 ms = 407 chunks/s |

**Whole world, end to end** (CLI, one run each): a synthetic Java world of 4 regions × 1024 full chunks
(16 MB of region files) → `.mcworld` (6.9 MB), including validation, zip and the atomic move:
`bridger -v convert <world> out.mcworld [--threads N]`. The `-v` log prints the time of each phase.

| Step (time since start) | `--threads 1` | all 16 threads |
|---|---|---|
| chunks read, decoded, translated, encoded and stored | 20.7 s | 1.6 s |
| database flushed | 23.4 s | 6.6 s |
| world validated (every subchunk decoded) | 25.2 s | 8.4 s |
| zipped and moved into place | 26.0 s | 9.2 s |

What changed to get there (same world, all threads): one LevelDB write batch per column and a 64 MB write
buffer for new worlds took the chunk phase from 9.9 s to 1.7 s; flushing the memtable instead of a full
`CompactRange` took the database step from 11.4 s to 4.9 s. What remains is single-threaded deflate inside
LevelDB: with deflate level 1 instead of the default the total was 6.0 s, but the world grew from 6.9 MB to
10.1 MB, so the default level was kept.

### Phase 6 baselines (2026-10-12, Machine A, `msvc-release`, medians of 3)

| Benchmark | What it measures | Result |
|---|---|---|
| `BM_TranslateToJava` | Bedrock → Java of the `BM_TranslateStructure` structure (8.4 M blocks; 262 k stairs get the shape rule, waterlogged ones layer 2) | 66.2 ms = 31.3 k sections/s |
| `BM_ChunkEncode` | Java chunk column → NBT → zlib (region writer) | 1.37 ms = 804 chunks/s |
| `BM_ChunkDecode` (re-run) | as in Phase 5 | 0.88 ms = 1.14 k chunks/s |
| `BM_ChunkDecodeTranslateWrite` (re-run) | as in Phase 5, now through `encode_column` + one write batch | 5.44 ms = 194 chunks/s (Phase 5: 2.54 ms; see note) |

The first `BM_TranslateToJava` measured 362 ms. A per-state cache of what the neighbour rules need (rule, facing,
half, connection flags), a cache of `with_property` results, and writing a position only when its state changed
brought it to 66 ms.

**Whole world, Bedrock → Java** (CLI, the 4096-chunk world from Phase 5 converted to `.mcworld`, then
`bridger convert big.mcworld <folder>`): `--threads 1` 21.9 s and 24.1 s; all 16 threads between 4.3 s and 17.1 s
over five runs. The machine ran at its 2.4 GHz base clock with other programs active during these runs, so the
multi-threaded figure varies widely; it needs a quiet re-measurement. Reading the world's chunk list alone
(`bridger info`) takes 1.0 s.

`bridger_bench_structures` (128 × 64 × 128 = 1 M blocks, 24 states, 64 chests; medians of 3) and the Bedrock
world reader:

| Benchmark | Result |
|---|---|
| `BM_SchemWrite` | 41.6 ms = 27.5 M blocks/s |
| `BM_StructureNbtWrite` / `Read` | 985 ms / 564 ms (one compound per block: the format itself is verbose) |
| `BM_LitematicWrite` / `Read` | 129 ms / 50.1 ms |
| `BM_McStructureWrite` / `Read` | 142 ms / 67.4 ms |
| `BM_LegacySchematicRead` | 72.2 ms = 16.0 M blocks/s |
| `BM_BedrockWorldRead` (`bench_anvil`; unzip + read 256 full columns) | 586 ms = 512 chunks/s |

Note: `BM_ChunkDecodeTranslateWrite` doubled between the Phase 5 and Phase 6 runs. The code path gained the
`EncodedColumn` copy and the 64 MB write buffer, but the same noisy conditions applied; it is recorded here as
measured and will be re-checked on a quiet machine before any claim is made.

### Phase 7–8 baselines (2026-10-13, Machine A, `msvc-release`, GPU NVIDIA GeForce RTX 4060 Laptop)

`bridger_bench_render --benchmark_repetitions=3 --benchmark_report_aggregates_only=true` (medians). Synthetic
128 × 64 × 128 terrain (≈ 512 K solid blocks with caves, grass surface, some glass) and a synthetic resource
pack; 274.5 k quads after face culling.

| Benchmark | Result |
|---|---|
| `BM_MeshStructure/0` (bake + mesh, all 16 threads) | 11.8 ms = 88.7 M blocks/s |
| `BM_MeshStructure/1` (one thread) | 82.4 ms = 12.7 M blocks/s |
| `BM_MeshSectionDense` (one 16³ section, random solid/air: 6.6 k quads, the worst case) | 1.55 ms |
| `BM_RenderFrame` (1920 × 1080 offscreen, 274.5 k quads, steady state) | 0.81 ms per frame (≈ 1230 frames/s) |

**Desktop app** (`bridger-gui.exe`, window 1440 × 900 physical pixels, vsync on a 60 Hz display; times from the
app's log, two runs each):

| Scenario | Result |
|---|---|
| Time to first frame, `tests/data/ingame/orientations.schem` (open → first frame showing it) | 19 ms |
| Time to first frame, `signs_beds.schem` (first open after start, textures read from the jar) | 392 ms |
| Real Java world "New World" (26.1.2, 7649 chunks), render distance 20: first frame | 15–21 ms |
| Same world: every chunk within 20 chunks streamed in | 2.3–3.0 s (1257 chunks, 7.6 M quads) |
| Frame rate with those 7.6 M quads loaded, orbiting | 60 fps (vsync-bound) |
| Bedrock world `AraluenBW1.21(4v4).mcworld` (36 chunks, translated to Java states on load) | first frame 44 ms; all chunks 152 ms |

What made the difference: reading files from the client jar. minizip's `locate_entry` scans the central
directory linearly; the jar has ~20 k entries and every model, blockstate and texture is a lookup. Indexing
the entry names once at open (`io::ZipReader`) cut baking for that world from 6.5 s to 84 ms (CLI
`bridger render ... --radius 12`: 441 chunks in 7.7 s before, 1.36 s after). Streaming also stopped retrying
chunks the world lists but cannot provide (partly generated), and centres on the orbit target instead of the
camera, which in orbit mode is far from what is shown.

An idle window renders nothing (the app redraws only when the camera, streaming or an animation changes), so
it uses no GPU time while you read the report.

### Experiment: greedy meshing of full cubes (2026-10-15, Machine A, not adopted)

The build specification asks for binary greedy meshing of full opaque cubes. It was implemented (equal faces of
single-variant solid cubes with the same ambient occlusion at all four corners merged into one quad with a
repeating texture; lighting identical to the per-face path) and measured against the per-face mesher, built from
the same commit and run alternately on the same machine:

| Measurement | Per-face | Greedy |
|---|---|---|
| `BM_MeshStructure/0` (synthetic terrain, all threads; medians of 3, two rounds) | 13.6–13.7 ms | 19.2–20.0 ms |
| `BM_MeshStructure/1` (one thread) | 159–168 ms | 255–281 ms |
| Quads, synthetic terrain | 274 542 | 238 035 (−13 %) |
| `BM_RenderFrame` (1080p) | 1.54–1.73 ms | 1.74–1.78 ms |
| Real Java world "New World", radius 12 (`bridger render`): quads | 2 682 082 | 2 595 565 (−3 %) |
| same: time to load and draw | 1.76 s | 2.04 s |

(The whole machine was slower than in the Phase 7–8 baselines during these runs; the two columns are comparable
with each other, not with older tables.) Real worlds barely merge: most surfaces are leaves (cutout), the common
natural blocks (grass, dirt, stone, sand) use random rotation variants, and smooth lighting differs across every
bump. Fewer than 4 % of quads disappeared while meshing got slower, so the per-face mesher stays. Greedy merging
fits distant LOD meshes, which have neither smooth lighting nor random rotations.

### Comparison with Chunker (2026-10-15, Machine A)

[Chunker](https://github.com/HiveGamesOSS/Chunker) 1.21.0 (CLI, `java -jar chunker-cli-1.21.0.jar -i <world> -o <dir>
-f BEDROCK_R26_50`, Java 26 runtime) against `bridger convert <world> out.mcworld` (`msvc-release`), on the same
Java 26.3 world ("New World", 16 region files, 50.2 MB; the Nether, the End and the entity regions removed so both
tools convert the same Overworld terrain). Five rounds, the two tools alternating, wall-clock time of the whole
process:

| Round | Bridger | Chunker |
|---|---|---|
| 1 | 100.4 s | 115.6 s |
| 2 | 24.4 s | 36.8 s |
| 3 | 15.1 s | 19.4 s |
| 4 | 14.8 s | 20.4 s |
| 5 | 9.7 s | 19.9 s |
| **Median / best** | **15.1 s / 9.7 s** | **20.4 s / 19.4 s** |

Other programs kept the CPU 40–80 % busy during the runs (round 1 especially), so the absolute times are not
baselines; the rounds are paired, and Bridger was faster in each. The outputs are not identical work: Bridger also
re-reads and validates the world and writes it zipped as one `.mcworld` (22.7 MB); Chunker writes a world folder
(22.9 MB). Chunker's time includes JVM start-up (under a second). Re-run on an idle machine before quoting a ratio.

### Old-version reading: A/B against the previous release (2026-10-15, Machine A)

Reading old worlds added work to shared paths: every Java palette entry passes a rename check, legacy
`.schematic` files and pre-1.13 chunks get a pass that restores door halves and block-entity states, and the
Bedrock reader reads each chunk's version byte. Commit `8e454ee` (before) and the new code were built with
`msvc-release` and run alternately, medians of 3 repetitions (5 for the last row), two rounds:

| Benchmark | Before | After |
|---|---|---|
| `BM_ChunkDecode` | 1.08–1.31 ms | 1.06–1.32 ms |
| `BM_ChunkDecodeTranslateWrite` | 2.45–2.63 ms | 2.43–3.32 ms |
| `BM_BedrockWorldRead` | 389–432 ms | 393–394 ms |
| `BM_StructureNbtRead` | 393–403 ms | 401–410 ms |
| `BM_LitematicRead` | 38.0–39.4 ms | 38.9–40.8 ms |
| `BM_SchemRead/1` | 63.4–92.4 ms | 81.4–93.6 ms |
| `BM_LegacySchematicRead` (three more rounds) | 39.8–50.8 ms | 44.8–53.7 ms |

Other programs kept the machine busy, and the same binary varied by about ±15 % between rounds; within that,
no benchmark changed. The rename check returns early unless the block name is one of the ten that changed, the
restoring pass skips sections whose palette has no upper door or plant half, and the Bedrock reader looks up
legacy keys (`LegacyTerrain`, 2D biomes, legacy extra data) only for chunks old enough to have them.

### Distant terrain (LOD) and its cache (2026-10-15, Machine A, `msvc-release`)

| Measurement | Result |
|---|---|
| `BM_LodColumn` (summarize a loaded 16 × 384 × 16 column + LOD mesh at 2-block cells; 194 quads) | 48.9 µs |
| `BM_LodMeshOnly` (the mesh alone) | 42.2 µs |
| first version of the summary (block by block through a callback, from the top of the column) | 1.1–2.7 ms per column |

The summary now walks the column's sections from the top, skips sections whose palette draws nothing, and reads
palette ids directly; that took it from milliseconds to about 5 µs.

`bridger render` of the Java world "New World" (7649 chunks) at radius 8 around the spawn, one run each:

| Setting | Columns | Quads | Time (load + draw) |
|---|---|---|---|
| radius 8 | 197 | 1 281 312 | 1.27 s |
| + distant terrain to 32 chunks, empty cache | 197 + 2918 distant | 1 404 912 | 1.55 s |
| + distant terrain to 32 chunks, cache filled | 197 + 2918 distant | 1 404 912 | 1.21 s |
| + distant terrain to 64 chunks (every chunk the world has) | 197 + 4046 distant | 1 424 753 | 1.69 s |

A distant column averages 42 quads, against about 6500 for a full-detail one, so the ring adds 10 % to the quad
count for 15 times as many columns. With the cache filled, the distant columns are not decoded at all (4.8 MB of
cache for this world).

### Target versions (2026-10-16, Machine A, `msvc-release`)

Writing for an older version adds one palette-stage pass per chunk (blocks, biomes, block entities). The Java world
"New World" (4243 chunks with terrain) converted to `.mcworld`, two alternating rounds: default (26.50) 16.7 s / 16.1 s,
`--target-version 1.20.80` 16.5 s / 8.8 s. The machine was busy (the same command varied by up to 2x), so the
measurement only shows that the pass is not a visible cost; no number is claimed for it.

### Desktop app on Linux: the scene through memory (2026-10-20, Machine A under WSL2, `posix-release`)

ADR 0010 shows the 3D scene on Linux and macOS by reading each frame back and handing it to the window system. Measured
by the smoke test on the Java test world (`bridger-gui --smoke-test=3 tests/data/javaworld/basic`, llvmpipe software
Vulkan, window 1440 x 900): 56 frames, **0.88 ms per frame** to copy the 5.2 MB frame into a `GdkMemoryTexture`, after
5.13 ms waiting for the (software) GPU to finish it. GTK's upload of the texture happens in its own frame and is not
included. The app draws only when something changes, so an idle window costs nothing.

### Linux (2026-10-19, Machine A under WSL2, `posix-release`, medians of 3)

The same laptop as Machine A, running Ubuntu 24.04 in WSL2 (16 threads, 15 GB given to the VM, files on the VM's
ext4 disk), GCC 13.3, `-O3` (CMake `Release`). Every `bridger_bench_*` with
`--benchmark_repetitions=3 --benchmark_report_aggregates_only=true`. This shows the port has no performance gap; it
is not a Linux vs. Windows comparison (different compiler, a VM).

| Benchmark | Result |
|---|---|
| `BM_SchemRead/1` (gzip) / `/0` (raw) | 40.7 ms = 206 M blocks/s / 29.8 ms = 282 M blocks/s |
| `BM_NbtParse/0` / `BM_NbtParse/1` | 1.41 GiB/s / 1.40 GiB/s |
| `BM_NbtMaterialize` / `BM_NbtWrite` | 269 MiB/s / 989 MiB/s |
| `BM_GzipDecompress` | 809 MiB/s |
| `BM_TranslateStructure` / `BM_TranslateToJava` | 21.5 ms = 95.3 k sections/s / 57.4 ms = 35.7 k sections/s |
| `BM_ChunkDecode` / `BM_ChunkEncode` | 0.77 ms = 1.30 k chunks/s / 0.41 ms = 2.44 k chunks/s |
| `BM_ChunkDecodeTranslateWrite` | 2.11 ms = 475 chunks/s |
| `BM_BedrockWorldRead` | 215 ms = 1.22 k chunks/s |
| `BM_SchemToMcworld` (incl. validation re-read and the atomic move) | 221 ms (1 M blocks) |
| `BM_StructureNbtRead` / `Write` | 213 ms / 294 ms |
| `BM_LitematicRead` / `Write` | 30.2 ms / 75.7 ms |
| `BM_McStructureRead` / `Write` | 46.2 ms / 63.5 ms |
| `BM_LegacySchematicRead` | 33.0 ms |
| `BM_DecodeVarint32/1048576/5000` / `BM_LoadBigEndianU64` | 279 M items/s / 22.9 GiB/s |

### Java 26.4 and Bedrock 26.70 (2026-12-11, Machine A, `msvc-release`, medians of 3)

Java 26.4 stores a biome per block beside the 4 x 4 x 4 cells, so each written section holds 4096 biome indices more.
`bridger_bench_anvil` (its chunk has two biomes):

| Benchmark | Result |
|---|---|
| `BM_ChunkEncode/5023` (the layout before 26.4) | 0.335 ms = 3.03 k chunks/s |
| `BM_ChunkEncode/5136` (26.4) | 0.896 ms = 1.11 k chunks/s |
| `BM_ChunkDecode` | 0.632 ms = 1.59 k chunks/s |
| `BM_ChunkDecodeTranslateWrite` | 1.57 ms = 637 chunks/s |
| `BM_TranslateStructure` / `BM_TranslateToJava` | 22.2 ms / 45.6 ms |
| `BM_SchemToMcworld` | 221 ms |
| `BM_McStructureRead` | 20.5 ms |

Every benchmark re-run is faster than its baseline above, which was measured under noisier conditions; no speed-up is
claimed.
