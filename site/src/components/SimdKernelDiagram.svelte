<script lang="ts">
  import { Card, CardHeader, CardTitle, CardDescription, CardPanel } from '#lib/components/ui/card/index.js';
  import { Button } from '#lib/components/ui/button/index.js';
  import { Slider } from '#lib/components/ui/slider/index.js';
  import { Switch } from '#lib/components/ui/switch/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';
  import { Meter, MeterTrack, MeterIndicator, MeterLabel, MeterValue } from '#lib/components/ui/meter/index.js';
  import { Play, Pause, StepForward } from '@lucide/svelte';

  let rows = $state(1);
  let inner = $state(128);
  let cols = $state(128);
  let hasSme2 = $state(true);
  let stepK = $state(0);
  let playing = $state(true);

  const presets = [
    { name: 'Digit L1 (1×784×128)', r: 1, k: 784, c: 128 },
    { name: 'Digit L2 (1×128×10)', r: 1, k: 128, c: 10 },
    { name: 'Small 8×8', r: 8, k: 8, c: 8 },
    { name: 'Crossover 12×12', r: 12, k: 12, c: 12 },
    { name: 'Medium 64×64', r: 64, k: 64, c: 64 },
    { name: 'Large 256×256', r: 256, k: 256, c: 256 }
  ];

  let work = $derived(rows * inner * cols);
  let flops = $derived(2 * work);

  // Exact dispatch condition from app/src/main/cpp/matmul.cpp
  type KernelKind = 'sme2' | 'neon-row' | 'neon-4x16';
  let kernel = $derived.by<KernelKind>(() => {
    if (hasSme2 && rows >= 5 && work >= 1000) return 'sme2';
    if (rows === 1) return 'neon-row';
    return 'neon-4x16';
  });

  let kernelTitle = $derived(
    kernel === 'sme2'
      ? 'ARMv9 SME2 ZA-Tile Outer Product (matmul_sme2)'
      : kernel === 'neon-row'
        ? 'ARM64 NEON Single-Row Register Accumulator (multiply_row)'
        : 'ARM64 NEON 4×16 Register-Tiled Micro-Kernel (matmul_neon)'
  );

  let kernelSummary = $derived(
    kernel === 'sme2'
      ? 'Rows ≥ 5 and M·K·N ≥ 1,000 with HWCAP2_SME | SME2 | SME_F32F32: pack_panels transposes A through ZA0, then multiply_panels issues 4× svmopa_za32_m outer products per k step.'
      : kernel === 'neon-row'
        ? 'Single input row bypasses the 4-row tail: keeps 16 output floats hot across 4× float32x4 vector registers (vld1q_f32_x4 + vfmaq_n_f32) with 4-lane and 2-lane tails.'
        : 'Small work or ≤4 rows avoids SME streaming-mode startup overhead: holds a 4×16 block of C across 16 NEON registers for the entire inner k loop.'
  );

  // Relative throughput model reflecting matmul.cpp comments (Tensor G6 crossover at 8x8 vs 12x12)
  let scores = $derived.by(() => {
    const portable = 12;
    const neon = rows === 1 ? 58 : Math.min(68, 42 + Math.log2(Math.max(4, work)) * 2.2);
    const sme2Raw = !hasSme2
      ? 0
      : rows < 5
        ? 22
        : work < 1000
          ? 28
          : Math.min(98, 56 + Math.log2(work / 1000) * 8.5);
    return { portable, neon: Math.round(neon), sme2: Math.round(sme2Raw) };
  });

  function applyPreset(p: (typeof presets)[number]) {
    rows = p.r;
    inner = p.k;
    cols = p.c;
    stepK = 0;
  }

  $effect(() => {
    if (!playing) return;
    const id = setInterval(() => {
      stepK = (stepK + 1) % 8;
    }, 680);
    return () => clearInterval(id);
  });
</script>

<section id="simd" class="scroll-mt-20">
  <div class="mb-5 space-y-1.5">
    <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
      02 · Adaptive SIMD &amp; Matrix Compute
    </p>
    <h2 class="text-2xl font-semibold tracking-tight text-foreground sm:text-3xl">
      Runtime NEON &amp; SME2 dispatch without crashing older CPUs
    </h2>
    <p class="max-w-3xl text-sm text-muted-foreground">
      Adjust matrix dimensions or toggle <code>AT_HWCAP2</code> SME2 support to see why <code>matmul.cpp</code> routes
      single-row digit inference to NEON, tiny matrices away from SME startup overhead, and large multi-row shapes to 4-tile ZA outer products.
    </p>
  </div>

  <Card>
    <CardHeader class="border-b border-border pb-4">
      <div class="flex flex-wrap items-center justify-between gap-3">
        <div>
          <CardTitle class="text-base">{kernelTitle}</CardTitle>
          <CardDescription class="mt-1">{kernelSummary}</CardDescription>
        </div>
        <div class="flex items-center gap-2.5">
          <Switch bind:checked={hasSme2} aria-label="Toggle CPU SME2 capability" />
          <span class="font-mono text-xs text-foreground">
            {hasSme2 ? 'AT_HWCAP2: SME2 ready' : 'AT_HWCAP2: NEON only'}
          </span>
        </div>
      </div>

      <div class="mt-3 flex flex-wrap gap-1.5">
        {#each presets as p}
          {@const active = rows === p.r && inner === p.k && cols === p.c}
          <Button
            size="xs"
            variant={active ? 'default' : 'outline'}
            onclick={() => applyPreset(p)}
          >
            {p.name}
          </Button>
        {/each}
      </div>
    </CardHeader>

    <CardPanel class="pt-5">
      <div class="grid gap-6 lg:grid-cols-[280px_1fr]">
        <!-- Sliders & Live Dispatch Metrics -->
        <div class="flex flex-col justify-between gap-5">
          <div class="space-y-4">
            <div class="space-y-2">
              <div class="flex justify-between text-xs">
                <span class="text-muted-foreground">Rows (M)</span>
                <span class="font-mono font-medium text-foreground tabular-nums">{rows}</span>
              </div>
              <Slider bind:value={rows} min={1} max={256} step={1} />
            </div>

            <div class="space-y-2">
              <div class="flex justify-between text-xs">
                <span class="text-muted-foreground">Inner (K)</span>
                <span class="font-mono font-medium text-foreground tabular-nums">{inner}</span>
              </div>
              <Slider bind:value={inner} min={8} max={784} step={8} />
            </div>

            <div class="space-y-2">
              <div class="flex justify-between text-xs">
                <span class="text-muted-foreground">Columns (N)</span>
                <span class="font-mono font-medium text-foreground tabular-nums">{cols}</span>
              </div>
              <Slider bind:value={cols} min={8} max={256} step={2} />
            </div>
          </div>

          <Separator />

          <div class="space-y-2 font-mono text-xs tabular-nums">
            <div class="flex justify-between">
              <span class="text-muted-foreground">Work (M·K·N)</span>
              <span class="text-foreground">{work.toLocaleString()}</span>
            </div>
            <div class="flex justify-between">
              <span class="text-muted-foreground">SME2 gate</span>
              <span class={rows >= 5 && work >= 1000 && hasSme2 ? 'text-teal-700 dark:text-teal-400' : 'text-muted-foreground'}>
                {rows >= 5 ? 'M≥5 ✓' : 'M<5 ✗'} · {work >= 1000 ? '≥1k ✓' : '<1k ✗'}
              </span>
            </div>
            <div class="flex justify-between">
              <span class="text-muted-foreground">FLOPs / call</span>
              <span class="text-foreground">{flops.toLocaleString()}</span>
            </div>
          </div>

          <Separator />

          <div class="space-y-3">
            <Meter value={scores.portable} max={100}>
              <div class="flex justify-between text-xs">
                <MeterLabel class="text-muted-foreground">Portable C++</MeterLabel>
                <MeterValue class="font-mono text-muted-foreground" />
              </div>
              <MeterTrack><MeterIndicator class="bg-neutral-400 dark:bg-neutral-600" /></MeterTrack>
            </Meter>

            <Meter value={scores.neon} max={100}>
              <div class="flex justify-between text-xs">
                <MeterLabel class="text-foreground">ARM64 NEON</MeterLabel>
                <MeterValue class="font-mono text-foreground" />
              </div>
              <MeterTrack><MeterIndicator class="bg-teal-600 dark:bg-teal-400" /></MeterTrack>
            </Meter>

            <Meter value={scores.sme2} max={100}>
              <div class="flex justify-between text-xs">
                <MeterLabel class="text-foreground">ARMv9 SME2 (ZA tiles)</MeterLabel>
                <MeterValue class="font-mono text-foreground" />
              </div>
              <MeterTrack><MeterIndicator class="bg-orange-600 dark:bg-orange-400" /></MeterTrack>
            </Meter>
          </div>
        </div>

        <!-- Interactive SVG Register / ZA-Tile Architecture Illustration -->
        <div class="flex min-w-0 flex-col gap-3">
          <div class="flex flex-wrap items-center justify-between gap-2">
            <span class="font-mono text-xs text-muted-foreground tabular-nums">
              Inner loop step k = {stepK} · Per-function target("sme2")
            </span>
            <div class="flex items-center gap-1.5">
              <Button size="xs" variant="outline" onclick={() => (playing = !playing)}>
                {#if playing}<Pause class="size-3.5" /> Pause{:else}<Play class="size-3.5" /> Animate{/if}
              </Button>
              <Button size="xs" variant="ghost" onclick={() => { playing = false; stepK = (stepK + 1) % 8; }}>
                <StepForward class="size-3.5" /> Step k
              </Button>
            </div>
          </div>

          <div class="rounded-xl border border-border bg-muted/30 p-4">
            <svg viewBox="0 0 640 290" class="w-full" aria-label="Interactive matrix register and ZA tile compute diagram">
              {#if kernel === 'sme2'}
                <!-- SME2 Packed Panel A -> Outer Product -> 4 ZA Tiles -->
                <text x="20" y="24" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.68">
                  1. pack_panels() via ZA0
                </text>
                <!-- Packed A column strip -->
                {#each Array(8) as _, colIdx}
                  {@const active = colIdx === stepK}
                  <rect
                    x={24 + colIdx * 18}
                    y="44"
                    width="14"
                    height="128"
                    rx="3"
                    fill={active ? '#ea580c' : 'currentColor'}
                    opacity={active ? 0.92 : 0.1}
                  />
                {/each}
                <text x="24" y="192" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
                  svld1(panel + k·SVL)
                </text>

                <!-- Outer product symbol -->
                <text x="190" y="114" font-size="22" font-family="Space Grotesk, sans-serif" fill="#ea580c" font-weight="600">⊗</text>

                <!-- 4-vector Row B -->
                <text x="232" y="24" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.68">
                  2. multiply_panels(): svld1_x4(b) → 4× svmopa_za32_m
                </text>
                {#each [0, 1, 2, 3] as tile}
                  <rect
                    x={232 + tile * 96}
                    y={44 + stepK * 6}
                    width="84"
                    height="14"
                    rx="3"
                    fill="#0d9488"
                    opacity="0.88"
                  />
                  <text
                    x={274 + tile * 96}
                    y={54 + stepK * 6}
                    text-anchor="middle"
                    font-size="9"
                    font-family="IBM Plex Mono, monospace"
                    fill="#ffffff"
                  >
                    b[{tile}]
                  </text>
                {/each}

                <!-- 4 ZA Accumulator Tiles -->
                {#each [0, 1, 2, 3] as tile}
                  <g transform="translate({232 + tile * 96}, 112)">
                    <rect
                      x="0"
                      y="0"
                      width="84"
                      height="84"
                      rx="6"
                      fill="none"
                      stroke="#ea580c"
                      stroke-width="1.5"
                    />
                    {#each Array(4) as _, rr}
                      {#each Array(4) as __, cc}
                        <rect
                          x={6 + cc * 18.5}
                          y={6 + rr * 18.5}
                          width="15"
                          height="15"
                          rx="2"
                          fill="#ea580c"
                          opacity={0.18 + ((stepK + 1) / 8) * 0.65}
                        />
                      {/each}
                    {/each}
                    <text x="42" y="104" text-anchor="middle" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor">
                      ZA tile {tile}
                    </text>
                  </g>
                {/each}

                <text x="24" y="264" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.72">
                  Outer products accumulate 1·SVL × 4·SVL elements of C in ZA0–ZA3, then svst1_hor_za32 writes rows.
                </text>
              {:else if kernel === 'neon-row'}
                <!-- Single-row NEON multiply_row -->
                <text x="24" y="26" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.65">
                  Single digit row (M = 1): broadcast scalar a[k] across 4× float32x4 vector accumulators
                </text>

                <!-- Input vector a[k] -->
                {#each Array(8) as _, idx}
                  {@const active = idx === stepK}
                  <rect
                    x={24 + idx * 24}
                    y="48"
                    width="20"
                    height="24"
                    rx="4"
                    fill={active ? '#0d9488' : 'currentColor'}
                    opacity={active ? 0.92 : 0.12}
                  />
                {/each}
                <text x="24" y="92" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
                  a[k = {stepK}] scalar broadcast (vfmaq_n_f32)
                </text>

                <!-- 4 x float32x4 register lanes = 16 floats -->
                {#each [0, 1, 2, 3] as vec}
                  <g transform="translate({24 + vec * 148}, 122)">
                    <rect x="0" y="0" width="136" height="68" rx="8" fill="none" stroke="#0d9488" stroke-width="1.4" />
                    <text x="10" y="18" font-size="10" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
                      sum.val[{vec}] (128-bit)
                    </text>
                    {#each [0, 1, 2, 3] as lane}
                      <rect
                        x={10 + lane * 30}
                        y="28"
                        width="24"
                        height="28"
                        rx="4"
                        fill="#0d9488"
                        opacity={0.22 + ((stepK + 1) / 8) * 0.68}
                      />
                    {/each}
                  </g>
                {/each}

                <text x="24" y="226" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.72">
                  Unrolled 16-column main loop (vld1q_f32_x4 / vst1q_f32_x4) + 4-lane &amp; 2-lane vector tails for 10 digit outputs.
                </text>
                <text x="24" y="252" font-size="11" font-family="IBM Plex Mono, monospace" fill="#0d9488">
                  Avoids SME2 startup penalty — zero wasted streaming rows when M = 1.
                </text>
              {:else}
                <!-- NEON 4x16 register tiled micro-kernel -->
                <text x="24" y="26" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.65">
                  NEON 4×16 micro-kernel: 16 vector registers hold a 4-row × 16-col tile of C across all k
                </text>

                <!-- 4 rows of A -->
                {#each [0, 1, 2, 3] as rr}
                  <rect
                    x={24 + stepK * 14}
                    y={56 + rr * 34}
                    width="12"
                    height="24"
                    rx="3"
                    fill="#0d9488"
                    opacity="0.92"
                  />
                  <rect x="24" y={56 + rr * 34} width="114" height="24" rx="4" fill="none" stroke="currentColor" opacity="0.2" />
                {/each}
                <text x="24" y="206" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
                  4 scalar dupes of A[i..i+3, k]
                </text>

                <!-- 4x4 grid of 128-bit NEON registers -->
                {#each [0, 1, 2, 3] as rr}
                  {#each [0, 1, 2, 3] as vv}
                    <rect
                      x={186 + vv * 106}
                      y={56 + rr * 34}
                      width="96"
                      height="24"
                      rx="5"
                      fill="#0d9488"
                      opacity={0.18 + ((stepK + 1) / 8) * 0.65}
                    />
                    <text
                      x={234 + vv * 106}
                      y={72 + rr * 34}
                      text-anchor="middle"
                      font-size="9.5"
                      font-family="IBM Plex Mono, monospace"
                      fill="currentColor"
                    >
                      v[{rr}][{vv}] · 4f
                    </text>
                  {/each}
                {/each}

                <text x="24" y="246" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.72">
                  16 accumulator registers + 4 loaded vectors of B + 4 broadcast lanes of A fit cleanly inside ARM64's 32 NEON registers.
                </text>
              {/if}
            </svg>
          </div>
        </div>
      </div>
    </CardPanel>
  </Card>
</section>
