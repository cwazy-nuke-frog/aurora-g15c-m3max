# G15C (Apple M3 Max) GPU work for Aurora Linux

Kernel and Mesa patches, test tools and findings from bringing the GPU of a
**MacBook Pro 16" M3 Max (J516M, T6034, G15C, 30 GPU cores)** to a usable state
on Aurora / Omarchy Linux. Everything here was developed and tested on that one
machine.

- Kernel base: omacom `linux-aurora`, branch `carry/aurora-7.3` at `3058cc5` (7.3.0)
- Mesa base: omacom Mesa at `e705eca833f` (Borealis Vulkan driver, `src/asahi/vulkan`)
- Boot loader: aura `1.0.0b13` (b17/b18 break J516M, see omacom/linux-aurora#540 and #575)

Related upstream threads: aurora-silicon/linux#4021 (M3 readiness, T6034 row),
aurora-silicon/linux#4900 (compute pool fix, draft PR), omacom/linux-aurora#520
(G15 hang recovery).

## Kernel patches (`kernel/`, apply in `series` order)

| Patch | What it does | Status |
|---|---|---|
| 0001 t6034-pmp-agx-request | Sets the power manager's GPU memory-bandwidth request on T6034: GPU DRAM bandwidth ~65 GB/s → 270-300 GB/s | in use |
| 0002 j516m-fan-manual-control | J516M device tree: fans can be driven by a user-space curve | in use |
| 0003 j516m-speaker-amp-config | J516M device tree: speaker amplifier configuration | in use |
| 0004 hang-owner-and-recovery-stats | Names the client of a hung submission; recovery counters in debugfs | in use |
| 0005 failed-vm-and-collateral-recovery | Only the guilty client's VM fails; work queued behind a hang survives | in use |
| 0006 alternate-uncached-allocator-sets | Render allocators switch to a fresh set after a recovery | in use |
| 0007 answer-pb-growth-during-recovery-drain | Answers parameter-buffer (PB) growth requests while a recovery drains (fixed a fail-stop) | in use |
| 0008 drain-kill-before-failstop | A drain that stalls gets one kill request before giving up | in use |
| 0009 no-publish-after-same-pass-vm-failure | Stops publishing jobs of a VM that failed in the same pass | in use |
| 0010 recovery-keeps-posted-pb-blocks | Recovery keeps the posted PB blocks instead of zeroing shared lists | in use |
| 0011 diag-pb-dump | DIAG: PB state dumps at chosen points | diagnostic |
| 0012 diag-runtime-settle | DIAG: runtime settle delays for timing experiments | diagnostic |
| 0014 reinit-gap-after-recovery-drain | At least 5 ms between a recovery's drain and the allocator re-init (re-init too early duplicated pages in the PB free list) | in use |
| 0015 pb-refuse-above-experiment | Runtime cap on PB growth (explicit refusal below the maximum) | in use |
| 0016 pb-refuse-above-default-on | That cap on by default at 3584 blocks | in use |
| 0017 diag-compute-dump-and-reseed | DIAG/TEST: debugfs dump of the compute pool manager | diagnostic |
| 0018 test-globals-set-and-compute-deadline | TEST: debugfs writes of the firmware's timeout words; runtime compute deadline | test only |
| 0019 test-runtime-deadline | TEST: runtime host deadline override | test only |
| **0020 compute-pool-table-entry-count** | **Fix: after a compute kill the GPU came back with 8 of its 22 compute pools until reboot** (see below) | in use, upstream draft PR #4900 |
| 0021 host-halt-for-unended-hangs | Experimental: asks the firmware to halt when a hang has no firmware event and the kill does not end it | experimental, not yet sufficient |
| 0022 host-halt-timeout-and-test-switch-scope | 0021 follow-up: host-halt recoveries report a timeout; test switch scope | experimental |

`packaging/linux-aurora.PKGBUILD` shows how the series is built.

## Mesa patches (`mesa/`, apply in `series` order)

| Patch | What it does |
|---|---|
| 0001 hk-g15-qualify-switch | `HK_G15_QUALIFY=name,...` exposes features under qualification on G15 (for CTS runs); G15 compute-derivative and R32F image-atomic paths; a register-allocator refusal instead of heap corruption |
| 0002 g15c-cluster-spill-groups-indirect | App indirect dispatch uses the native groups-mode launch (no helper kernel; **~2.7x faster per indirect dispatch**), plus a "cluster spill" no-op launch that worked around the post-kill state; `HK_G15_QUALIFY=sparse` |
| 0003 g15c-drop-cluster-spill | Turns the cluster spill off again: the hangs it avoided were the post-kill state that kernel 0020 fixes. Small launches 8-42% faster, CTS unchanged |
| 0004 g15c-strict-sparse-residency | G15C strict sparse residency for buffers (see below). Sparse is still only exposed with `HK_G15_QUALIFY=sparse` |
| 0005 g15c-unbound-sparse-zero-page-ro | Unbound sparse buffer pages map the zero page read-only instead of nothing, so fixed-function units that fault on unmapped memory read zero; shader stores to them are still dropped |

`packaging/mesa-aurora.PKGBUILD` shows how the series is built.

## Findings

**Compute kill leaves the GPU degraded until reboot (kernel 0020).**
After the kernel ends a hung compute job, the compute pool's manager is flagged
and the GPU rebuilds the pool's free list from the pool table at the next compute
job. The number of u64 table entries it reads is the manager word at `+0x44`.
A table entry is a page run, the GPU address with the page count in bits 63:52
(the driver's `1 << 62` = 1024 pages = one 4 MiB pool); each pool's 0x40-byte row
is one entry and seven empty ones. The driver lists 22 pools but `+0x44` was
`0x40` (64 entries, 8 pools), so every rebuild produced 8192 pages instead of
22528 and large workgroups hung until reboot. With `+0x44 = 176`, three kills in
a row (one right after a render-hang recovery) each restore 22528 pages, and the
1/100 Vulkan CTS sample on that boot matches a clean boot case for case
(13177 pass, 0 fail; before: 567 timeouts and a fail-stop).

**Strict sparse residency (Mesa 0004).** DirectX 12 feature level 12_0 needs
tiled resources tier 2, which needs `sparseResidencyNonResidentStrict`: reads of
unbound memory return zero, writes to it are discarded. The driver mapped every
unbound page to one shared, writable page, so a write into one unbound region
showed up in every other (21 of the strict CTS cases failed), and it reported
strict residency to vkd3d-proton anyway. Measured on G15C: shader-core loads and
stores (compute, vertex, fragment) to an unmapped page read zero and are dropped
without a fault (`tests/softfault/`), while the texture unit and the PBE fault.
0004 leaves unbound pages of a sparse buffer's writable view unmapped, reads texel
buffers through the read-only view (zero page for unbound pages), and fills sparse
buffers with shader stores. A game then hit a fault from another fixed-function
unit on an unmapped sparse page, so 0005 maps those pages to the zero page
read-only instead: every unit can read it, and a shader store to a read-only page
is dropped without a fault (measured the same way). Strict sparse cases: 36 pass /
3 fail (was 18 / 21); full sparse list 10944 pass / 5 fail; no regression in the
1/100 sample or the compute + geometry + tessellation lists; without
`HK_G15_QUALIFY=sparse` the 1/100 sample matches the driver without these patches
case for case.

**Host halt request (kernel 0021, experimental).** A message of type 5 on the
doorbell endpoint (`0x0085 << 48 | halt counter`) makes the firmware halt for a
host recovery, 2 ms after the request. But work that was running is then
dropped without being reported complete, so the recovery cannot drain it yet and
still ends in a fail-stop. Open.

**Witcher 3 (DX12) status.** With sparse exposed it starts and renders its menu
correctly. Before Mesa 0004, in the world the tiler's parameter buffer ran away
(one render asked for 300+ MB, every request from the same tiler position) with
flickering, growing geometry; at the kernel's PB cap the tiler kept asking and the
hang ended in a fail-stop. With 0004/0005 the runaway is gone (the buffer stays
small), but the game still loses its device while loading the world: a
fixed-function unit reads an address outside the user address range (ending in
`...80000080` in both runs), i.e. it follows a bogus pointer, most likely from a
resource descriptor. Recovery is contained (the desktop keeps running). Open.

## Test tools (`tests/`)

`tests/build.sh` builds everything (needs `glslc`, Vulkan, EGL/GLESv2 headers).

- `hang/hang` (GLES) and `hang/vkhang`: fragment, vertex, compute and PB-growth hangs, bystanders
- `hang/vkindirect`: one dispatch of a chosen shape, checked (`VKI_SHADER=count|add|store|spin`)
- `hang/vkdispatchbench`: per-dispatch cost (wall and GPU timestamps); `spill-ab.sh` A/B script
- `hang/compute-kill-fix-verify.sh`: the kernel 0020 verification (pool size after kills, probes)
- `hang/host-halt-test.sh`: kernel 0021 test (forces an ineffective kill)
- `hang/run.sh` and the other scripts: the hang-recovery regression runs behind #520
- `softfault/vksoftfault{,-gfx}`: raw-address reads and writes of unmapped GPU memory
  from compute, vertex and fragment shaders
- `cts/cts-guarded.sh`, `cts/vk-cts-run.sh`: parallel Vulkan CTS runner that stops every
  `deqp-vk` at the first GPU timeout or kill

Most tests hang the GPU on purpose. Run them on a fresh boot, and expect to reboot
if a recovery fails.

## Not included

No Apple firmware, binaries, symbol names or disassembly. Everything above is our
own description of measured behaviour and of interfaces the driver already uses.

## License

Each kernel and Mesa patch is offered under the license of the files it modifies
(the kernel's GPU driver files are `GPL-2.0-only OR MIT`, Mesa's are MIT). The test
tools and scripts are MIT (see `LICENSE`).
