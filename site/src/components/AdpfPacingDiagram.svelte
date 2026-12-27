<script lang="ts">
  import { Card, CardHeader, CardTitle, CardDescription, CardPanel } from '#lib/components/ui/card/index.js';
  import { Tabs, TabsList, TabsTab } from '#lib/components/ui/tabs/index.js';
  import { Slider } from '#lib/components/ui/slider/index.js';
  import { Switch } from '#lib/components/ui/switch/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';

  let refreshHz = $state('120');
  let hintEnabled = $state(true);
  let workload = $state(42);
  let phaseTick = $state(0);

  let budgetMs = $derived(1000 / Number(refreshHz));

  // Deterministic frame-duration trace modeling BM_frame/plain vs BM_frame/hinted (app_benchmark.cpp)
  let frames = $derived.by(() => {
    const baseWork = (workload / 100) * (budgetMs * 0.62) + 1.1;
    const out: { idx: number; waitMs: number; workMs: number; missed: boolean }[] = [];
    for (let i = 0; i < 24; i++) {
      const k = i + phaseTick;
      const wave = Math.sin(k * 0.72) * 0.5 + 0.5;
      const spike = (k * 7) % 11 === 0 ? 1.55 : (k * 5) % 9 === 0 ? 1.28 : 1.0;
      const waitMs = 0.7 + ((k * 3) % 5) * 0.18;
      // Without HintSession, sleeping between frames makes the scheduler drop CPU clocks -> inflated work + p99 spikes
      const governorPenalty = hintEnabled ? 1.0 : 1.48 + wave * 0.42;
      const jitter = hintEnabled ? 0.92 + wave * 0.16 : spike;
      const workMs = Math.min(budgetMs * 1.45, baseWork * governorPenalty * jitter);
      out.push({
        idx: i,
        waitMs,
        workMs,
        missed: workMs > budgetMs
      });
    }
    return out;
  });

  let stats = $derived.by(() => {
    const sorted = [...frames.map((f) => f.workMs)].sort((a, b) => a - b);
    const avg = sorted.reduce((s, v) => s + v, 0) / sorted.length;
    const p99 = sorted[Math.min(sorted.length - 1, Math.floor(sorted.length * 0.96))];
    const missed = frames.filter((f) => f.missed).length;
    return { avg, p99, missed };
  });

  $effect(() => {
    const id = setInterval(() => {
      phaseTick = (phaseTick + 1) % 120;
    }, 520);
    return () => clearInterval(id);
  });

  const maxChartMs = $derived(Math.max(budgetMs * 1.4, 18));
  const chartH = 160;
  const baseY = 180;
  const budgetY = $derived(baseY - (budgetMs / maxChartMs) * chartH);
</script>

<section id="adpf" class="scroll-mt-20">
  <div class="mb-5 space-y-1.5">
    <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
      04 · ADPF HintSession &amp; Dynamic Refresh Pacing
    </p>
    <h2 class="text-2xl font-semibold tracking-tight text-foreground sm:text-3xl">
      Preventing CPU sleep penalties on 60–120 Hz render threads
    </h2>
    <p class="max-w-3xl text-sm text-muted-foreground">
      <code>AChoreographer_registerRefreshRateCallback</code> updates the frame target automatically, and
      <code>HintSession::report</code> times only active work after <code>begin_frame()</code> — never blocking waits.
    </p>
  </div>

  <Card>
    <CardHeader class="border-b border-border pb-4">
      <div class="flex flex-wrap items-center justify-between gap-4">
        <Tabs bind:value={refreshHz} class="max-w-full">
          <TabsList variant="underline" class="max-w-full overflow-x-auto">
            <TabsTab value="60">60 Hz · 16.7 ms</TabsTab>
            <TabsTab value="90">90 Hz · 11.1 ms</TabsTab>
            <TabsTab value="120">120 Hz · 8.3 ms</TabsTab>
          </TabsList>
        </Tabs>

        <div class="flex items-center gap-2.5">
          <Switch bind:checked={hintEnabled} aria-label="Toggle ADPF HintSession" />
          <span class="font-mono text-xs text-foreground">
            {hintEnabled ? 'HintSession active (BM_frame/hinted)' : 'No hints (BM_frame/plain)'}
          </span>
        </div>
      </div>
    </CardHeader>

    <CardPanel class="space-y-5 pt-5">
      <div class="grid gap-6 lg:grid-cols-[260px_1fr]">
        <!-- Controls & Live Telemetry -->
        <div class="flex flex-col justify-between gap-5">
          <div class="space-y-2">
            <div class="flex justify-between text-xs">
              <span class="text-muted-foreground">Frame workload</span>
              <span class="font-mono text-foreground tabular-nums">{workload}%</span>
            </div>
            <Slider bind:value={workload} min={15} max={85} step={1} />
            <p class="text-xs text-muted-foreground">
              {hintEnabled
                ? 'Scheduler receives actual active duration every frame and holds performance clocks.'
                : 'Thread sleeps between VSyncs, looking idle so the governor scales down CPU frequency.'}
            </p>
          </div>

          <Separator />

          <div class="space-y-2.5 font-mono text-xs tabular-nums">
            <div class="flex justify-between">
              <span class="text-muted-foreground">Target period</span>
              <span class="text-foreground">{budgetMs.toFixed(2)} ms</span>
            </div>
            <div class="flex justify-between">
              <span class="text-muted-foreground">Mean active work</span>
              <span class="text-foreground">{stats.avg.toFixed(2)} ms</span>
            </div>
            <div class="flex justify-between">
              <span class="text-muted-foreground">p99 active work</span>
              <span class={stats.p99 > budgetMs ? 'text-orange-600 dark:text-orange-400 font-semibold' : 'text-teal-700 dark:text-teal-400 font-semibold'}>
                {stats.p99.toFixed(2)} ms
              </span>
            </div>
            <div class="flex justify-between">
              <span class="text-muted-foreground">Dropped deadlines</span>
              <span class={stats.missed > 0 ? 'text-orange-600 dark:text-orange-400 font-semibold' : 'text-foreground'}>
                {stats.missed} / {frames.length} frames
              </span>
            </div>
          </div>
        </div>

        <!-- Live Frame-Budget Oscilloscope -->
        <div class="rounded-xl border border-border bg-muted/30 p-4">
          <svg viewBox="0 0 640 220" class="w-full" aria-label="Animated ADPF frame pacing timeline">
            <!-- Horizontal reference lines -->
            <line x1="36" y1={baseY} x2="624" y2={baseY} stroke="currentColor" stroke-width="1" opacity="0.22" />
            <line
              x1="36"
              y1={budgetY}
              x2="624"
              y2={budgetY}
              stroke={hintEnabled ? '#0d9488' : '#ea580c'}
              stroke-width="1.4"
              stroke-dasharray="5 4"
            />
            <text
              x="622"
              y={budgetY - 6}
              text-anchor="end"
              font-size="10.5"
              font-family="IBM Plex Mono, monospace"
              fill={hintEnabled ? '#0d9488' : '#ea580c'}
            >
              VSync budget {budgetMs.toFixed(1)} ms ({refreshHz} Hz)
            </text>

            <!-- Bars: bottom grey slice = excluded begin_frame() wait, top colored slice = reported active work -->
            {#each frames as f, i}
              {@const x = 44 + i * 24}
              {@const waitH = (f.waitMs / maxChartMs) * chartH}
              {@const workH = (f.workMs / maxChartMs) * chartH}
              <rect
                {x}
                y={baseY - waitH}
                width="16"
                height={waitH}
                rx="2"
                fill="currentColor"
                opacity="0.18"
              />
              <rect
                {x}
                y={baseY - waitH - workH}
                width="16"
                height={workH}
                rx="2"
                fill={f.missed ? '#ea580c' : '#0d9488'}
                opacity={f.missed ? 0.92 : 0.8}
              />
            {/each}

            <!-- Legend strip inside SVG (clean lines, zero pills/badges) -->
            <rect x="44" y="198" width="12" height="8" rx="1.5" fill="currentColor" opacity="0.22" />
            <text x="62" y="206" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
              begin_frame() wait (not timed)
            </text>
            <rect x="278" y="198" width="12" height="8" rx="1.5" fill="#0d9488" opacity="0.85" />
            <text x="296" y="206" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
              active work within target
            </text>
            <rect x="474" y="198" width="12" height="8" rx="1.5" fill="#ea580c" opacity="0.92" />
            <text x="492" y="206" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
              missed VSync
            </text>
          </svg>
        </div>
      </div>
    </CardPanel>
  </Card>
</section>
