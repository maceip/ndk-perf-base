<script lang="ts">
  import { Button } from '#lib/components/ui/button/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';
  import { Moon, Sun, ArrowUpRight, Cpu } from '@lucide/svelte';
  import SiteOverview from './components/SiteOverview.svelte';
  import HeroPipeline from './components/HeroPipeline.svelte';
  import SimdKernelDiagram from './components/SimdKernelDiagram.svelte';
  import VulkanSdfDiagram from './components/VulkanSdfDiagram.svelte';
  import AdpfPacingDiagram from './components/AdpfPacingDiagram.svelte';
  import BinaryReleaseDiagram from './components/BinaryReleaseDiagram.svelte';

  let dark = $state(false);

  $effect(() => {
    const prefersDark = window.matchMedia('(prefers-color-scheme: dark)').matches;
    dark = prefersDark;
  });

  $effect(() => {
    document.documentElement.classList.toggle('dark', dark);
  });

  const navItems = [
    { href: '#overview', label: 'Why & Start' },
    { href: '#pipeline', label: 'Pipeline' },
    { href: '#simd', label: 'NEON & SME2' },
    { href: '#vulkan', label: 'Vulkan SDF' },
    { href: '#adpf', label: 'ADPF Pacing' },
    { href: '#release', label: 'ELF & Checks' }
  ];
</script>

<div class="min-h-screen overflow-x-clip bg-background text-foreground">
  <!-- Minimal Sticky Navigation Header -->
  <header class="sticky top-0 z-30 border-b border-border bg-background/92 backdrop-blur-sm">
    <div class="container flex h-14 items-center justify-between gap-4">
      <a href="#overview" class="flex items-center gap-2.5 text-sm font-semibold tracking-tight text-foreground">
        <Cpu class="size-4.5 text-teal-700 dark:text-teal-400" />
        <span>ndk-perf-base</span>
      </a>

      <nav class="hidden items-center gap-6 text-sm text-muted-foreground md:flex" aria-label="Optimization sections">
        {#each navItems as item}
          <a href={item.href} class="transition-colors hover:text-foreground">{item.label}</a>
        {/each}
      </nav>

      <div class="flex items-center gap-2">
        <Button
          size="xs"
          variant="outline"
          href="https://github.com/maceip/ndk-perf-base"
          target="_blank"
          rel="noreferrer"
        >
          GitHub
          <ArrowUpRight class="size-3.5" />
        </Button>
        <Button
          size="icon-xs"
          variant="outline"
          onclick={() => (dark = !dark)}
          aria-label={dark ? 'Switch to light theme' : 'Switch to dark theme'}
        >
          {#if dark}
            <Sun class="size-3.5" />
          {:else}
            <Moon class="size-3.5" />
          {/if}
        </Button>
      </div>
    </div>
  </header>

  <!-- Single-Page Interactive Illustrations -->
  <main class="container space-y-16 py-10 sm:space-y-20 sm:py-14">
    <SiteOverview />
    <Separator />
    <HeroPipeline />
    <Separator />
    <SimdKernelDiagram />
    <Separator />
    <VulkanSdfDiagram />
    <Separator />
    <AdpfPacingDiagram />
    <Separator />
    <BinaryReleaseDiagram />
  </main>

  <footer class="border-t border-border py-8">
    <div class="container flex flex-col items-start justify-between gap-3 text-xs text-muted-foreground sm:flex-row sm:items-center">
      <span>
        Built with Svelte 5 &amp; Coss UI-Svelte to illustrate the native optimizations in
        <a
          href="https://github.com/maceip/ndk-perf-base"
          target="_blank"
          rel="noreferrer"
          class="text-foreground underline underline-offset-4"
        >
          maceip/ndk-perf-base
        </a>.
      </span>
      <span class="font-mono">C++20 · Vulkan 1.3 · ARM64 NEON · ARMv9 SME2 · ADPF · 16 KB ELF</span>
    </div>
  </footer>
</div>
