<script lang="ts">
  import { Frame, FramePanel } from '#lib/components/ui/frame/index.js';
  import { Tabs, TabsList, TabsTab, TabsPanel } from '#lib/components/ui/tabs/index.js';
  import { Switch } from '#lib/components/ui/switch/index.js';
  import { Progress } from '#lib/components/ui/progress/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';

  let activeTab = $state('binary');
  let releaseLto = $state(true);
  let aligned16k = $state(true);
  let interleaved = $state(true);

  const exportedDebug = [
    'JNI_OnLoad',
    '_ZN11DigitCanvasC1E8Listener',
    '_ZN8Renderer10draw_frameE...',
    '_Z11matmul_neonPKfS0_Pfmmm',
    '_Z11matmul_sme2PKfS0_Pfmmm',
    '_Z11score_digitRKSt5arrayIfLm784EE',
    'app_tests (GoogleTest)',
    '+ 184 internal C++ symbols'
  ];

  // Thermal drift benchmark runs: device warms linearly across runs 1..12
  const runs = Array.from({ length: 12 }, (_, i) => {
    const thermal = 1 + i * 0.022;
    const seqBranch = i < 6 ? 'baseline' : 'branch';
    const intBranch = i % 2 === 0 ? 'baseline' : 'branch';
    const kind = interleaved ? intBranch : seqBranch;
    const baseMs = 1.42;
    return {
      run: i + 1,
      kind,
      ms: Number((baseMs * thermal * (kind === 'branch' ? 0.99 : 1.0)).toFixed(3))
    };
  });

  let benchSummary = $derived.by(() => {
    const a = runs.filter((r) => r.kind === 'baseline').map((r) => r.ms);
    const b = runs.filter((r) => r.kind === 'branch').map((r) => r.ms);
    const meanA = a.reduce((s, v) => s + v, 0) / a.length;
    const meanB = b.reduce((s, v) => s + v, 0) / b.length;
    const delta = ((meanB - meanA) / meanA) * 100;
    return { meanA, meanB, delta };
  });
</script>

<section id="release" class="scroll-mt-20">
  <div class="mb-5 space-y-1.5">
    <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
      05 · Zero-I/O Binary Packaging &amp; Native Release Gates
    </p>
    <h2 class="text-2xl font-semibold tracking-tight text-foreground sm:text-3xl">
      Compile-time embedding, link-time stripping &amp; automated verification
    </h2>
    <p class="max-w-3xl text-sm text-muted-foreground">
      Explore how <code>CMakeLists.txt</code>, <code>libapp.map.txt</code>, and the reusable
      <code>io.github.maceip.native-checks</code> Gradle plugin keep <code>libapp.so</code> small, aligned, and regression-free.
    </p>
  </div>

  <Frame>
    <FramePanel class="p-5 sm:p-6">
      <Tabs bind:value={activeTab}>
        <TabsList variant="underline" class="mb-5 max-w-full overflow-x-auto">
          <TabsTab value="binary">#embed &amp; -flto Stripping</TabsTab>
          <TabsTab value="pages">16 KB Page Alignment</TabsTab>
          <TabsTab value="bench">Interleaved Benchmarks</TabsTab>
        </TabsList>

        <!-- TAB 1: C23 #embed + LTO + Version Script -->
        <TabsPanel value="binary">
          <div class="grid gap-6 lg:grid-cols-[1fr_1fr]">
            <div class="min-w-0 space-y-4">
              <div class="flex flex-wrap items-center justify-between gap-2">
                <div>
                  <h3 class="text-sm font-semibold text-foreground">ELF Symbol Table &amp; LTO</h3>
                  <p class="text-xs text-muted-foreground">
                    Toggle between Debug and Release (<code>-flto</code> + <code>--version-script=libapp.map.txt</code>).
                  </p>
                </div>
                <div class="flex items-center gap-2">
                  <Switch bind:checked={releaseLto} aria-label="Toggle Release LTO and version script" />
                  <span class="font-mono text-xs text-foreground">{releaseLto ? 'Release' : 'Debug'}</span>
                </div>
              </div>

              <div class="space-y-2 rounded-xl border border-border bg-muted/30 p-4 font-mono text-xs">
                <div class="flex justify-between text-muted-foreground">
                  <span>Exported dynamic symbols</span>
                  <span class="text-foreground tabular-nums">{releaseLto ? '1 symbol' : '191 symbols'}</span>
                </div>
                <Progress value={releaseLto ? 6 : 100} />

                <div class="mt-3 space-y-1">
                  {#each exportedDebug as sym, idx}
                    {@const kept = idx === 0 || !releaseLto}
                    <div
                      class="flex items-center justify-between rounded px-2 py-1 transition-opacity {kept
                        ? 'bg-background text-foreground'
                        : 'text-muted-foreground line-through opacity-35'}"
                    >
                      <span class="truncate">{sym}</span>
                      <span class="ml-2 shrink-0 text-[10px]">{idx === 0 ? 'global' : releaseLto ? 'local *' : 'exported'}</span>
                    </div>
                  {/each}
                </div>
              </div>
            </div>

            <div class="min-w-0 space-y-4">
              <div>
                <h3 class="text-sm font-semibold text-foreground">C23 <code>#embed</code> inside <code>libapp.so</code></h3>
                <p class="text-xs text-muted-foreground">
                  SPIR-V shaders and trained float weights live directly in read-only memory — zero APK asset extraction or runtime shader compilation.
                </p>
              </div>

              <div class="rounded-xl border border-border bg-muted/30 p-4">
                <svg viewBox="0 0 420 235" class="w-full" aria-label="ELF binary layout with C23 embed sections">
                  <rect x="12" y="12" width="396" height="210" rx="10" fill="none" stroke="currentColor" stroke-width="1.3" opacity="0.28" />
                  <text x="24" y="34" font-size="11" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
                    libapp.so · C++20 OBJECT library ({releaseLto ? '-flto stripped' : 'unstripped + tests'})
                  </text>

                  <!-- .text -->
                  <rect x="24" y="48" width={releaseLto ? 160 : 240} height="42" rx="6" fill="#0d9488" opacity="0.82" />
                  <text x="34" y="67" font-size="11" font-family="IBM Plex Mono, monospace" fill="#ffffff">.text (inlined kernels)</text>
                  <text x="34" y="81" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="#ffffff" opacity="0.85">
                    {releaseLto ? 'Cross-TU LTO + dead-code strip' : 'No LTO · full debug frames'}
                  </text>

                  <!-- .rodata #embed blocks -->
                  <rect x="24" y="102" width="114" height="52" rx="6" fill="currentColor" opacity="0.1" stroke="currentColor" stroke-opacity="0.3" />
                  <text x="34" y="122" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor">ink.vert.spv</text>
                  <text x="34" y="140" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.65">#embed SPIR-V</text>

                  <rect x="148" y="102" width="114" height="52" rx="6" fill="currentColor" opacity="0.1" stroke="currentColor" stroke-opacity="0.3" />
                  <text x="158" y="122" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor">ink.frag.spv</text>
                  <text x="158" y="140" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.65">#embed SPIR-V</text>

                  <rect x="272" y="102" width="124" height="52" rx="6" fill="#ea580c" opacity="0.18" stroke="#ea580c" stroke-opacity="0.55" />
                  <text x="282" y="122" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor">digits.bin</text>
                  <text x="282" y="140" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.72">alignas(Weights)</text>

                  <!-- .dynsym -->
                  <rect x="24" y="168" width={releaseLto ? 132 : 372} height="38" rx="6" fill={releaseLto ? '#0d9488' : '#ea580c'} opacity="0.2" stroke={releaseLto ? '#0d9488' : '#ea580c'} />
                  <text x="34" y="191" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="currentColor">
                    {releaseLto ? '.dynsym: JNI_OnLoad' : '.dynsym: 191 symbols + libapp_tests.so'}
                  </text>
                </svg>
              </div>
            </div>
          </div>
        </TabsPanel>

        <!-- TAB 2: 16 KB ELF Page-Size Alignment -->
        <TabsPanel value="pages">
          <div class="space-y-5">
            <div class="flex flex-wrap items-center justify-between gap-3">
              <div>
                <h3 class="text-sm font-semibold text-foreground">Android 15+ 16 KB Memory Page Check (<code>checkPageSizes</code>)</h3>
                <p class="text-xs text-muted-foreground">
                  The <code>native-checks</code> Gradle plugin parses every ELF <code>PT_LOAD</code> header in the APK and rejects any library with <code>p_align &lt; 16 KB</code>.
                </p>
              </div>
              <div class="flex items-center gap-2">
                <Switch bind:checked={aligned16k} aria-label="Toggle 16 KB ELF alignment" />
                <span class="font-mono text-xs text-foreground">{aligned16k ? 'p_align = 16 KB (0x4000)' : 'p_align = 4 KB (0x1000)'}</span>
              </div>
            </div>

            <div class="rounded-xl border border-border bg-muted/30 p-4">
              <svg viewBox="0 0 640 165" class="w-full" aria-label="ELF PT_LOAD 16 KB page boundary diagram">
                <!-- 16 KB hardware page boundaries -->
                {#each [0, 1, 2, 3, 4] as pageIdx}
                  {@const x = 24 + pageIdx * 140}
                  <line x1={x} y1="16" x2={x} y2="132" stroke="currentColor" stroke-width="1.2" stroke-dasharray="4 4" opacity="0.35" />
                  <text x={x + 4} y="28" font-size="10" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.65">
                    {pageIdx * 16} KB
                  </text>
                {/each}

                <!-- PT_LOAD segments -->
                {#if aligned16k}
                  <rect x="24" y="50" width="132" height="44" rx="6" fill="#0d9488" opacity="0.82" />
                  <text x="36" y="70" font-size="11" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 0 (R)</text>
                  <text x="36" y="85" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="#ffffff" opacity="0.85">0x0000 · aligned</text>

                  <rect x="164" y="50" width="210" height="44" rx="6" fill="#0d9488" opacity="0.82" />
                  <text x="176" y="70" font-size="11" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 1 (R+X)</text>
                  <text x="176" y="85" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="#ffffff" opacity="0.85">0x4000 · aligned</text>

                  <rect x="444" y="50" width="128" height="44" rx="6" fill="#0d9488" opacity="0.82" />
                  <text x="456" y="70" font-size="11" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 2 (R+W)</text>
                  <text x="456" y="85" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="#ffffff" opacity="0.85">0xC000 · aligned</text>
                {:else}
                  <rect x="24" y="50" width="106" height="44" rx="6" fill="#0d9488" opacity="0.55" />
                  <text x="34" y="76" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 0 (R)</text>

                  <rect x="138" y="50" width="194" height="44" rx="6" fill="#ea580c" opacity="0.88" />
                  <text x="148" y="70" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 1 (R+X)</text>
                  <text x="148" y="85" font-size="9.5" font-family="IBM Plex Mono, monospace" fill="#ffffff">straddles 16 KB boundary!</text>

                  <rect x="340" y="50" width="118" height="44" rx="6" fill="#ea580c" opacity="0.88" />
                  <text x="350" y="76" font-size="10.5" font-family="IBM Plex Mono, monospace" fill="#ffffff">PT_LOAD 2 (R+W)</text>
                {/if}

                <text
                  x="24"
                  y="148"
                  font-size="10.5"
                  font-family="IBM Plex Mono, monospace"
                  fill={aligned16k ? '#0d9488' : '#ea580c'}
                >
                  {aligned16k
                    ? 'PASS: Every ELF PT_LOAD starts on a 16 KB boundary — works on 4 KB & 16 KB Android kernels.'
                    : 'FAIL: R+X and R+W share a 16 KB page — dynamic linker rejects dlopen() on 16 KB devices.'}
                </text>
              </svg>
            </div>
          </div>
        </TabsPanel>

        <!-- TAB 3: Interleaved Benchmark Regression Gate -->
        <TabsPanel value="bench">
          <div class="space-y-5">
            <div class="flex flex-wrap items-center justify-between gap-3">
              <div>
                <h3 class="text-sm font-semibold text-foreground">Thermal-Drift-Proof Benchmark Comparison (<code>compareNativeBenchmarks</code>)</h3>
                <p class="text-xs text-muted-foreground">
                  Alternating baseline and branch binaries on the same phone cancels out CPU heating drift before flagging regressions.
                </p>
              </div>
              <div class="flex items-center gap-2">
                <Switch bind:checked={interleaved} aria-label="Toggle interleaved benchmark execution" />
                <span class="font-mono text-xs text-foreground">{interleaved ? 'Interleaved A / B / A / B' : 'Sequential AAAAAA → BBBBBB'}</span>
              </div>
            </div>

            <div class="grid gap-5 lg:grid-cols-[1fr_220px]">
              <div class="rounded-xl border border-border bg-muted/30 p-4">
                <svg viewBox="0 0 540 165" class="w-full" aria-label="Interleaved versus sequential benchmark thermal drift comparison">
                  <line x1="28" y1="130" x2="520" y2="130" stroke="currentColor" opacity="0.22" />
                  {#each runs as r, i}
                    {@const x = 36 + i * 40}
                    {@const h = ((r.ms - 1.2) / 0.7) * 95}
                    <rect
                      {x}
                      y={130 - h}
                      width="26"
                      height={h}
                      rx="4"
                      fill={r.kind === 'baseline' ? '#64748b' : '#0d9488'}
                      opacity="0.86"
                    />
                    <text
                      x={x + 13}
                      y="146"
                      text-anchor="middle"
                      font-size="10"
                      font-family="IBM Plex Mono, monospace"
                      fill="currentColor"
                      opacity="0.72"
                    >
                      {r.kind === 'baseline' ? 'A' : 'B'}
                    </text>
                  {/each}
                  <!-- Rising thermal trend line -->
                  <line x1="40" y1="98" x2="504" y2="34" stroke="#ea580c" stroke-width="1.3" stroke-dasharray="4 3" />
                  <text x="504" y="24" text-anchor="end" font-size="10" font-family="IBM Plex Mono, monospace" fill="#ea580c">
                    SoC temperature rises across runs →
                  </text>
                </svg>
              </div>

              <div class="flex flex-col justify-between rounded-xl border border-border bg-muted/20 p-4 font-mono text-xs tabular-nums">
                <div class="space-y-2.5">
                  <div class="flex justify-between">
                    <span class="text-muted-foreground">Baseline (A)</span>
                    <span class="text-foreground">{benchSummary.meanA.toFixed(3)} ms</span>
                  </div>
                  <div class="flex justify-between">
                    <span class="text-muted-foreground">Branch (B)</span>
                    <span class="text-foreground">{benchSummary.meanB.toFixed(3)} ms</span>
                  </div>
                  <Separator />
                  <div class="flex justify-between">
                    <span class="text-muted-foreground">Measured diff</span>
                    <span class={Math.abs(benchSummary.delta) > 3 ? 'text-orange-600 dark:text-orange-400 font-semibold' : 'text-teal-700 dark:text-teal-400 font-semibold'}>
                      {benchSummary.delta >= 0 ? '+' : ''}{benchSummary.delta.toFixed(1)}%
                    </span>
                  </div>
                </div>

                <p class="mt-3 font-sans text-xs text-muted-foreground">
                  {interleaved
                    ? 'Both commits experience the same thermal curve — true ~0% diff measured cleanly.'
                    : 'Running B after A hits thermal throttling and triggers a false regression alarm.'}
                </p>
              </div>
            </div>
          </div>
        </TabsPanel>
      </Tabs>
    </FramePanel>
  </Frame>
</section>
