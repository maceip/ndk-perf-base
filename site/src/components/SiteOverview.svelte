<script lang="ts">
  import { Frame, FramePanel } from '#lib/components/ui/frame/index.js';
  import { Tabs, TabsList, TabsTab, TabsPanel } from '#lib/components/ui/tabs/index.js';
  import { Button } from '#lib/components/ui/button/index.js';
  import { Input } from '#lib/components/ui/input/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';
  import { ArrowUpRight, ArrowDown, Check, Copy, Terminal, Layers, Wrench, ShieldCheck } from '@lucide/svelte';
  import LiquidAndroidHero from './LiquidAndroidHero.svelte';

  let activeTab = $state('why');
  let selectedPain = $state(0);
  let selectedLayer = $state(0);
  let appName = $state('Ink Example');
  let pkgName = $state('dev.ink.example');
  let copied = $state(false);

  const painPoints = [
    {
      title: 'Official NDK samples warn against copying them',
      problem: 'android/ndk-samples explicitly notes it is not a template — demos omit release hardening, packaging gates, and clean project renaming.',
      solution: 'Ready-to-fork GitHub template with a real end-to-end app (Vulkan 1.3 + CPU fallback + NEON/SME2 inference) and a one-command renamer.',
      file: 'tools/rename_project.py',
      cmd: 'python3 tools/rename_project.py --name "My App" --package dev.my.app'
    },
    {
      title: 'JNI, NDK & CMake churn breaks new setups',
      problem: 'Wiring modern AGP, beta NDKs, CMake 4, C++20/C23 flags, clang-tidy, and explicit JNI method registration takes days to get right.',
      solution: 'Pre-wired C++20 OBJECT library, JNI_OnLoad + RegisterNatives, clang-tidy android-* checks, and ANDROID_WEAK_API_DEFS=ON compile guards.',
      file: 'app/src/main/cpp/CMakeLists.txt',
      cmd: './gradlew :app:assembleDebug'
    },
    {
      title: 'Android CLI builds & release checks drift fast',
      problem: 'Shipping native code requires 16 KB page alignment, stripped release symbols, Vulkan validation, and thermal-stable benchmarks across API levels.',
      solution: 'Bundled io.github.maceip.native-checks Gradle plugin plus GitHub Actions CI running API 29 software & API 35 auto-renderer suites.',
      file: 'native-checks/ + .github/workflows/build.yml',
      cmd: './gradlew check checkPageSizes && ./gradlew checkNative'
    },
    {
      title: 'Debug-only testing hides release bugs',
      problem: 'LTO, version scripts, and stripped test libraries change behavior between debug and release APKs — and GPU misuse slips past unit tests.',
      solution: 'Dedicated releaseCheck variant runs full device tests on optimized release code with Vulkan validation layers toggled on automatically.',
      file: 'app/build.gradle.kts',
      cmd: './gradlew :app:assembleRelease && python3 tools/check_release.py'
    }
  ];

  const stackLayers = [
    {
      layer: 'Kotlin & Android UI',
      version: 'Kotlin 2.5.20-Beta1 · SDK 37.2 (min 24)',
      where: 'gradle/libs.versions.toml · app/build.gradle.kts',
      detail: 'Progressive mode, power-assert in tests, full return-value checker, SurfaceView unbuffered touch dispatch, and experimental Kotlin flags tested in LanguageFeaturesTest.'
    },
    {
      layer: 'Build & Android CLI',
      version: 'AGP 9.7.0-alpha01 · Gradle 9.10.0-milestone-3 · JDK 21',
      where: 'gradle/wrapper/gradle-wrapper.properties',
      detail: 'Zero-IDE CLI workflow: single commands build debug/release APKs, run host + device tests, verify 16 KB ELF alignment, and guard release binaries against leaked test libs.'
    },
    {
      layer: 'JNI & Native Toolchain',
      version: 'NDK r31 beta 1 (31.0.16996043) · CMake 4.4.5 · C++20',
      where: 'app/src/main/cpp/CMakeLists.txt · app.cpp',
      detail: 'Explicit JNI_OnLoad registration, thread_local JVM attachment, ANDROID_WEAK_API_DEFS=ON for safe __builtin_available guards, -flto + version script, and C23 #embed.'
    },
    {
      layer: 'GPU, SIMD & Pacing',
      version: 'Vulkan 1.3 · ARM64 NEON · ARMv9 SME2 · ADPF',
      where: 'renderer.cpp · matmul.cpp · matmul_sme2.cpp · hint_session.h',
      detail: 'Dedicated ALooper/AChoreographer render thread, pre-rotated dynamic rendering with ANativeWindow CPU fallback, runtime HWCAP2 SME2 dispatch, and HintSession frame pacing.'
    },
    {
      layer: 'Automated Native Quality Gates',
      version: 'native-checks 0.1.0 · GoogleTest · Google Benchmark',
      where: 'native-checks/src/main/kotlin/...',
      detail: 'Reusable Gradle plugin providing checkPageSizes (16 KB ELF), compareNativeBenchmarks (interleaved thermal-drift protection), and checkReleaseOnDevice (Vulkan validation).'
    }
  ];

  // Exact validation rules from tools/rename_project.py
  let cleanName = $derived(appName.trim() || 'Ink Example');
  let cleanPkg = $derived(pkgName.trim() || 'dev.ink.example');
  let validName = $derived(/^[A-Za-z0-9][A-Za-z0-9 _.-]*$/.test(cleanName));
  let validPkg = $derived(
    cleanPkg.split('.').length >= 2 &&
      cleanPkg.split('.').every((part) => /^[a-z][a-z0-9_]*$/.test(part))
  );
  let jniClassPath = $derived(cleanPkg.replaceAll('.', '/') + '/DigitCanvas');

  let rewriteTargets = $derived([
    { file: 'settings.gradle.kts', change: `rootProject.name = "${cleanName}"` },
    { file: 'app/build.gradle.kts', change: `namespace & applicationId = "${cleanPkg}"` },
    { file: 'app/src/main/cpp/CMakeLists.txt', change: `project("${cleanName}" ...)` },
    { file: 'app/src/main/cpp/app.cpp', change: `FindClass("${jniClassPath}")` },
    { file: 'app/src/main/res/layout/activity_main.xml', change: `<${cleanPkg}.DrawingView ... />` },
    { file: 'app/src/*/java/' + cleanPkg.replaceAll('.', '/') + '/*.kt', change: 'Moves main, test & androidTest sources' }
  ]);

  let cliSnippet = $derived(
    `python3 tools/rename_project.py --name "${cleanName}" --package ${cleanPkg} --dry-run\n` +
      `python3 tools/rename_project.py --name "${cleanName}" --package ${cleanPkg}\n` +
      `./gradlew :app:assembleDebug`
  );

  async function copyCommands() {
    try {
      await navigator.clipboard.writeText(cliSnippet);
      copied = true;
      setTimeout(() => (copied = false), 1600);
    } catch {
      copied = false;
    }
  }
</script>

<section id="overview" class="scroll-mt-20">
  <div class="mb-8 space-y-4">
    <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
      Bleeding-Edge Android NDK Project Template
    </p>

    <h1 class="max-w-4xl text-4xl font-semibold tracking-tight text-foreground sm:text-5xl lg:text-6xl">
      Start new native Android apps without fighting JNI, NDK, or CLI build churn.
    </h1>

    <p class="max-w-3xl text-base leading-relaxed text-muted-foreground sm:text-lg">
      Even Google’s official <code>android/ndk-samples</code> repository warns that it isn’t a good template to copy.
      Keeping JNI plumbing, beta NDKs, CMake, AGP, Kotlin, 16 KB page alignment, and Android CLI workflows working
      together is tedious — so <code class="text-foreground">ndk-perf-base</code> keeps a bleeding-edge, release-hardened
      foundation ready to clone, rename in one command, and build on.
    </p>

    <div class="flex flex-wrap items-center gap-2.5 pt-1">
      <Button
        href="https://github.com/maceip/ndk-perf-base/generate"
        target="_blank"
        rel="noreferrer"
      >
        Use this template
        <ArrowUpRight class="size-4" />
      </Button>
      <Button variant="outline" href="#pipeline">
        Explore the 5 optimizations
        <ArrowDown class="size-4" />
      </Button>
      <Button
        variant="ghost"
        href="https://github.com/maceip/ndk-perf-base"
        target="_blank"
        rel="noreferrer"
      >
        Browse source
        <ArrowUpRight class="size-4" />
      </Button>
    </div>
  </div>

  <!-- Liquid-Metal Animated 3D Android Mascot Parallax Exploding Hero Card -->
  <LiquidAndroidHero />

  <!-- Interactive Overview Instrument -->
  <Frame>
    <FramePanel class="p-5 sm:p-6">
      <Tabs bind:value={activeTab}>
        <TabsList variant="underline" class="mb-6 max-w-full overflow-x-auto">
          <TabsTab value="why">
            <ShieldCheck class="size-4" />
            Why it exists
          </TabsTab>
          <TabsTab value="start">
            <Terminal class="size-4" />
            Rename &amp; start
          </TabsTab>
          <TabsTab value="stack">
            <Layers class="size-4" />
            Bleeding-edge stack
          </TabsTab>
        </TabsList>

        <!-- TAB 1: Why this template exists (Interactive problem -> solution explorer) -->
        <TabsPanel value="why">
          <div class="grid gap-6 lg:grid-cols-[1fr_1.15fr]">
            <div class="flex min-w-0 flex-col gap-1.5">
              {#each painPoints as item, i}
                <button
                  type="button"
                  onclick={() => (selectedPain = i)}
                  class="flex items-start gap-3 rounded-lg px-3 py-3 text-left transition-colors {selectedPain === i
                    ? 'bg-muted text-foreground'
                    : 'text-muted-foreground hover:bg-muted/50 hover:text-foreground'}"
                >
                  <span
                    class="mt-0.5 font-mono text-xs tabular-nums {selectedPain === i
                      ? 'font-semibold text-teal-700 dark:text-teal-400'
                      : 'text-muted-foreground'}"
                  >
                    0{i + 1}
                  </span>
                  <div class="min-w-0 flex-1">
                    <div class="text-sm font-semibold text-foreground">{item.title}</div>
                    <div class="mt-0.5 font-mono text-[11px] text-muted-foreground">{item.file}</div>
                  </div>
                </button>
              {/each}
            </div>

            <div class="flex min-w-0 flex-col justify-between gap-5 rounded-xl border border-border bg-muted/25 p-5">
              <div class="space-y-4">
                <div class="space-y-1">
                  <div class="font-mono text-[11px] tracking-wider text-orange-600 dark:text-orange-400 uppercase">
                    Typical NDK / sample repo friction
                  </div>
                  <p class="text-sm leading-relaxed text-muted-foreground">
                    {painPoints[selectedPain].problem}
                  </p>
                </div>

                <Separator />

                <div class="space-y-1">
                  <div class="font-mono text-[11px] tracking-wider text-teal-700 dark:text-teal-400 uppercase">
                    How ndk-perf-base solves it out of the box
                  </div>
                  <p class="text-sm leading-relaxed text-foreground">
                    {painPoints[selectedPain].solution}
                  </p>
                </div>
              </div>

              <div class="rounded-lg border border-border bg-background px-3.5 py-2.5 font-mono text-xs text-foreground">
                <span class="mr-1.5 select-none text-muted-foreground">$</span>{painPoints[selectedPain].cmd}
              </div>
            </div>
          </div>
        </TabsPanel>

        <!-- TAB 2: Interactive Rename Simulator (tools/rename_project.py) -->
        <TabsPanel value="start">
          <div class="grid gap-6 lg:grid-cols-[310px_1fr]">
            <div class="min-w-0 space-y-4">
              <div>
                <h2 class="text-sm font-semibold text-foreground">Interactive project rename preview</h2>
                <p class="mt-1 text-xs text-muted-foreground">
                  Type your app name and reverse-domain package to see everything <code>tools/rename_project.py</code> rewires automatically.
                </p>
              </div>

              <div class="space-y-3">
                <div class="space-y-1.5">
                  <div class="flex items-baseline justify-between text-xs">
                    <label for="tmpl-app-name" class="font-medium text-foreground">App name</label>
                    {#if !validName}
                      <span class="font-mono text-[11px] text-orange-600 dark:text-orange-400">Alphanumeric start required</span>
                    {/if}
                  </div>
                  <Input id="tmpl-app-name" bind:value={appName} placeholder="Ink Example" />
                </div>

                <div class="space-y-1.5">
                  <div class="flex items-baseline justify-between text-xs">
                    <label for="tmpl-pkg-name" class="font-medium text-foreground">Package ID</label>
                    {#if !validPkg}
                      <span class="font-mono text-[11px] text-orange-600 dark:text-orange-400">Lowercase a.b.c required</span>
                    {/if}
                  </div>
                  <Input id="tmpl-pkg-name" bind:value={pkgName} placeholder="dev.ink.example" />
                </div>
              </div>

              <Separator />

              <div class="space-y-2">
                <div class="flex items-center justify-between">
                  <span class="font-mono text-[11px] text-muted-foreground">CLI quickstart (Python 3 + JDK 21)</span>
                  <Button size="xs" variant="ghost" onclick={copyCommands}>
                    {#if copied}
                      <Check class="size-3.5 text-teal-600" />
                      Copied
                    {:else}
                      <Copy class="size-3.5" />
                      Copy
                    {/if}
                  </Button>
                </div>
                <pre class="overflow-x-auto rounded-lg border border-border bg-muted/40 p-3 font-mono text-[11px] leading-relaxed text-foreground">{cliSnippet}</pre>
              </div>
            </div>

            <!-- Live Rewritten Files Illustration -->
            <div class="flex min-w-0 flex-col justify-between gap-4 rounded-xl border border-border bg-muted/25 p-4 sm:p-5">
              <div class="flex flex-wrap items-baseline justify-between gap-2">
                <span class="text-sm font-semibold text-foreground">Files &amp; JNI descriptors updated in one pass</span>
                <span class="font-mono text-xs text-teal-700 dark:text-teal-400">
                  Leaves native-checks plugin &amp; libapp.so intact
                </span>
              </div>

              <div class="space-y-2 font-mono text-xs">
                {#each rewriteTargets as row}
                  <div class="flex flex-col gap-0.5 rounded-lg border border-border/80 bg-background px-3 py-2 sm:flex-row sm:items-center sm:justify-between sm:gap-4">
                    <span class="truncate text-muted-foreground">{row.file}</span>
                    <span class="truncate text-foreground">{row.change}</span>
                  </div>
                {/each}
              </div>

              <p class="text-xs text-muted-foreground">
                Supports Android 7.0 (API 24) through SDK 37, with offline precompiled SPIR-V shaders and trained digit weights checked in so first build needs zero extra tools.
              </p>
            </div>
          </div>
        </TabsPanel>

        <!-- TAB 3: Interactive Bleeding-Edge Stack Map -->
        <TabsPanel value="stack">
          <div class="grid gap-6 lg:grid-cols-[1.1fr_1fr]">
            <!-- Interactive Architectural Stack SVG/Buttons -->
            <div class="flex min-w-0 flex-col gap-2">
              {#each stackLayers as item, idx}
                <button
                  type="button"
                  onclick={() => (selectedLayer = idx)}
                  class="flex items-center justify-between gap-3 rounded-lg border px-3.5 py-2.5 text-left transition-colors {selectedLayer === idx
                    ? 'border-foreground bg-muted'
                    : 'border-border bg-background hover:bg-muted/40'}"
                >
                  <div class="min-w-0">
                    <div class="text-sm font-semibold text-foreground">{item.layer}</div>
                    <div class="truncate font-mono text-[11px] text-muted-foreground">{item.version}</div>
                  </div>
                  <div
                    class="h-2.5 w-2.5 shrink-0 rounded-full {selectedLayer === idx
                      ? 'bg-teal-600 dark:bg-teal-400'
                      : 'bg-border'}"
                  ></div>
                </button>
              {/each}
            </div>

            <!-- Selected Stack Layer Detail -->
            <div class="flex min-w-0 flex-col justify-between gap-4 rounded-xl border border-border bg-muted/25 p-5">
              <div class="space-y-3">
                <div class="flex items-center gap-2 text-teal-700 dark:text-teal-400">
                  <Wrench class="size-4" />
                  <span class="font-mono text-xs">{stackLayers[selectedLayer].where}</span>
                </div>
                <h2 class="text-lg font-semibold text-foreground">
                  {stackLayers[selectedLayer].layer}
                </h2>
                <p class="font-mono text-xs text-foreground">
                  {stackLayers[selectedLayer].version}
                </p>
                <Separator />
                <p class="text-sm leading-relaxed text-muted-foreground">
                  {stackLayers[selectedLayer].detail}
                </p>
              </div>

              <div class="grid grid-cols-3 gap-3 border-t border-border pt-3.5 font-mono text-xs">
                <div>
                  <div class="text-muted-foreground">Min SDK</div>
                  <div class="mt-0.5 text-foreground">API 24</div>
                </div>
                <div>
                  <div class="text-muted-foreground">Target SDK</div>
                  <div class="mt-0.5 text-foreground">API 37</div>
                </div>
                <div>
                  <div class="text-muted-foreground">Native std</div>
                  <div class="mt-0.5 text-foreground">C++20 / C23</div>
                </div>
              </div>
            </div>
          </div>
        </TabsPanel>
      </Tabs>
    </FramePanel>
  </Frame>
</section>
