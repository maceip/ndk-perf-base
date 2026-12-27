<script lang="ts">
  import { Frame, FramePanel } from '#lib/components/ui/frame/index.js';
  import { Button } from '#lib/components/ui/button/index.js';
  import { Switch } from '#lib/components/ui/switch/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';
  import { RotateCcw, Pencil, Cpu, Layers, Zap, Activity } from '@lucide/svelte';

  interface Seg {
    x0: number;
    y0: number;
    x1: number;
    y1: number;
  }

  const CANVAS_W = 280;
  const CANVAS_H = 280;
  const GRID = 28;

  let unbuffered = $state(true);
  let segments = $state<Seg[]>([]);
  let samplePoints = $state<{ x: number; y: number; historical: boolean }[]>([]);
  let activeStage = $state(0);
  let drawing = $state(false);
  let lastPt = $state<{ x: number; y: number } | null>(null);
  let pendingBuffered: { x: number; y: number }[] = [];
  let flushTimer: ReturnType<typeof setInterval> | null = null;
  let canvasEl = $state<HTMLCanvasElement | null>(null);

  const stages = [
    {
      title: 'Unbuffered Touch',
      detail: 'requestUnbufferedDispatch + historical samples',
      file: 'DrawingView.kt',
      icon: Pencil
    },
    {
      title: 'Registered JNI',
      detail: 'JNI_OnLoad + RegisterNatives + thread_local env',
      file: 'app.cpp',
      icon: Zap
    },
    {
      title: 'Native Render Thread',
      detail: 'ALooper + AChoreographer off the UI thread',
      file: 'digit_canvas.cpp',
      icon: Activity
    },
    {
      title: 'Vulkan 1.3 Surface',
      detail: 'Instanced SDF segments + CPU fallback',
      file: 'renderer.cpp',
      icon: Layers
    },
    {
      title: 'On-Device NEON Net',
      detail: '28×28 centroid rasterizer → 784→128→10',
      file: 'digit_network.cpp',
      icon: Cpu
    }
  ];

  // Exact centroid-weighted 28x28 rasterization ported from app/src/main/cpp/digit_image.cpp
  let raster28 = $derived.by(() => {
    const img = new Float32Array(GRID * GRID);
    if (segments.length === 0) return img;
    const kRadius = 1.2;
    const kBox = 20.0 - 2.0 * kRadius;
    const kMiddle = GRID / 2.0;

    let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity;
    let weight = 0, cx = 0, cy = 0;
    for (const s of segments) {
      left = Math.min(left, s.x0, s.x1);
      right = Math.max(right, s.x0, s.x1);
      top = Math.min(top, s.y0, s.y1);
      bottom = Math.max(bottom, s.y0, s.y1);
      const len = Math.hypot(s.x1 - s.x0, s.y1 - s.y0) + 1e-6;
      weight += len;
      cx += len * (s.x0 + s.x1) * 0.5;
      cy += len * (s.y0 + s.y1) * 0.5;
    }
    cx /= weight;
    cy /= weight;
    const extent = Math.max(right - left, bottom - top);
    const scale = extent > 0 ? kBox / extent : 1;

    for (const s of segments) {
      const x0 = (s.x0 - cx) * scale + kMiddle;
      const y0 = (s.y0 - cy) * scale + kMiddle;
      const x1 = (s.x1 - cx) * scale + kMiddle;
      const y1 = (s.y1 - cy) * scale + kMiddle;
      const minX = Math.max(0, Math.floor(Math.min(x0, x1) - kRadius - 1));
      const maxX = Math.min(GRID - 1, Math.ceil(Math.max(x0, x1) + kRadius + 1));
      const minY = Math.max(0, Math.floor(Math.min(y0, y1) - kRadius - 1));
      const maxY = Math.min(GRID - 1, Math.ceil(Math.max(y0, y1) + kRadius + 1));
      const dx = x1 - x0, dy = y1 - y0;
      const lenSq = Math.max(dx * dx + dy * dy, 1e-6);

      for (let r = minY; r <= maxY; r++) {
        for (let c = minX; c <= maxX; c++) {
          const px = c + 0.5 - x0;
          const py = r + 0.5 - y0;
          const t = Math.max(0, Math.min(1, (px * dx + py * dy) / lenSq));
          const dist = Math.hypot(px - t * dx, py - t * dy);
          const ink = Math.max(0, Math.min(1, kRadius + 0.5 - dist));
          const idx = r * GRID + c;
          if (ink > img[idx]) img[idx] = ink;
        }
      }
    }
    return img;
  });

  let activePixels = $derived.by(() => {
    let n = 0;
    for (let i = 0; i < raster28.length; i++) if (raster28[i] > 0.15) n++;
    return n;
  });

  function pulsePipeline() {
    activeStage = 0;
    for (let i = 1; i < stages.length; i++) {
      setTimeout(() => {
        activeStage = i;
      }, i * 110);
    }
  }

  function redrawCanvas() {
    if (!canvasEl) return;
    const ctx = canvasEl.getContext('2d');
    if (!ctx) return;
    const dpr = window.devicePixelRatio || 1;
    if (canvasEl.width !== CANVAS_W * dpr) {
      canvasEl.width = CANVAS_W * dpr;
      canvasEl.height = CANVAS_H * dpr;
    }
    ctx.save();
    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, CANVAS_W, CANVAS_H);

    // Subtle crosshair guides centered at (0,0) just like DrawingView.kt
    ctx.strokeStyle = 'rgba(120, 130, 140, 0.16)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(CANVAS_W / 2, 14);
    ctx.lineTo(CANVAS_W / 2, CANVAS_H - 14);
    ctx.moveTo(14, CANVAS_H / 2);
    ctx.lineTo(CANVAS_W - 14, CANVAS_H / 2);
    ctx.stroke();

    // Ink strokes
    const inkColor = getComputedStyle(document.documentElement).getPropertyValue('--foreground').trim() || '#1f2937';
    ctx.strokeStyle = inkColor;
    ctx.lineWidth = 14;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    for (const s of segments) {
      ctx.beginPath();
      ctx.moveTo(s.x0, s.y0);
      ctx.lineTo(s.x1, s.y1);
      ctx.stroke();
    }

    // Touch sample markers (accent dots showing sub-frame historical vs VSync batched cadence)
    for (const p of samplePoints) {
      ctx.beginPath();
      ctx.arc(p.x, p.y, p.historical ? 2.4 : 3.2, 0, Math.PI * 2);
      ctx.fillStyle = p.historical ? '#0d9488' : '#ea580c';
      ctx.fill();
    }
    ctx.restore();
  }

  $effect(() => {
    segments;
    samplePoints;
    redrawCanvas();
  });

  function pointerCoords(e: PointerEvent): { x: number; y: number } {
    const rect = canvasEl!.getBoundingClientRect();
    return {
      x: ((e.clientX - rect.left) / rect.width) * CANVAS_W,
      y: ((e.clientY - rect.top) / rect.height) * CANVAS_H
    };
  }

  function appendPoint(pt: { x: number; y: number }, historical: boolean) {
    if (!lastPt) {
      lastPt = pt;
      segments = [...segments, { x0: pt.x, y0: pt.y, x1: pt.x + 0.1, y1: pt.y + 0.1 }];
      samplePoints = [...samplePoints, { ...pt, historical }];
      return;
    }
    segments = [...segments, { x0: lastPt.x, y0: lastPt.y, x1: pt.x, y1: pt.y }];
    samplePoints = [...samplePoints, { ...pt, historical }];
    lastPt = pt;
  }

  function onPointerDown(e: PointerEvent) {
    if (!canvasEl) return;
    canvasEl.setPointerCapture(e.pointerId);
    drawing = true;
    const pt = pointerCoords(e);
    lastPt = null;
    appendPoint(pt, false);
    pulsePipeline();

    if (!unbuffered) {
      if (flushTimer) clearInterval(flushTimer);
      flushTimer = setInterval(() => {
        if (pendingBuffered.length > 0) {
          const latest = pendingBuffered[pendingBuffered.length - 1];
          pendingBuffered = [];
          appendPoint(latest, false);
          pulsePipeline();
        }
      }, 65);
    }
  }

  function onPointerMove(e: PointerEvent) {
    if (!drawing || !canvasEl) return;
    if (unbuffered) {
      const coalesced = typeof e.getCoalescedEvents === 'function' ? e.getCoalescedEvents() : [e];
      const list = coalesced.length > 0 ? coalesced : [e];
      for (let i = 0; i < list.length; i++) {
        appendPoint(pointerCoords(list[i]), i < list.length - 1);
      }
      activeStage = 2;
    } else {
      pendingBuffered.push(pointerCoords(e));
    }
  }

  function onPointerUp() {
    drawing = false;
    lastPt = null;
    pendingBuffered = [];
    if (flushTimer) {
      clearInterval(flushTimer);
      flushTimer = null;
    }
    if (segments.length > 0) pulsePipeline();
  }

  function clearCanvas() {
    segments = [];
    samplePoints = [];
    lastPt = null;
    activeStage = 0;
  }

  function drawPreset(digit: '3' | '8' | '5') {
    clearCanvas();
    const pts: { x: number; y: number }[] = [];
    const steps = unbuffered ? 44 : 11;
    for (let i = 0; i <= steps; i++) {
      const t = i / steps;
      if (digit === '3') {
        if (t < 0.5) {
          const a = -Math.PI * 0.78 + t * 2 * Math.PI * 1.28;
          pts.push({ x: 140 + Math.cos(a) * 52, y: 100 + Math.sin(a) * 42 });
        } else {
          const a = -Math.PI * 0.5 + (t - 0.5) * 2 * Math.PI * 1.32;
          pts.push({ x: 140 + Math.cos(a) * 58, y: 184 + Math.sin(a) * 48 });
        }
      } else if (digit === '8') {
        const a = t * Math.PI * 2;
        pts.push({
          x: 140 + Math.sin(a * 2) * 56,
          y: 140 - Math.cos(a) * 86
        });
      } else {
        if (t < 0.28) {
          const u = t / 0.28;
          pts.push({ x: 192 - u * 96, y: 64 });
        } else if (t < 0.52) {
          const u = (t - 0.28) / 0.24;
          pts.push({ x: 96, y: 64 + u * 66 });
        } else {
          const u = (t - 0.52) / 0.48;
          const a = -Math.PI * 0.65 + u * Math.PI * 1.45;
          pts.push({ x: 142 + Math.cos(a) * 56, y: 174 + Math.sin(a) * 52 });
        }
      }
    }
    const nextSegs: Seg[] = [];
    const nextPts: { x: number; y: number; historical: boolean }[] = [];
    for (let i = 0; i < pts.length; i++) {
      nextPts.push({ ...pts[i], historical: unbuffered && i % 3 !== 0 });
      if (i > 0) {
        nextSegs.push({ x0: pts[i - 1].x, y0: pts[i - 1].y, x1: pts[i].x, y1: pts[i].y });
      }
    }
    segments = nextSegs;
    samplePoints = nextPts;
    pulsePipeline();
  }

  // Seed an initial crisp digit "8" on mount so the visualization is alive immediately.
  $effect(() => {
    if (segments.length === 0 && samplePoints.length === 0) {
      drawPreset('8');
    }
  });
</script>

<section id="pipeline" class="scroll-mt-20">
  <div class="mb-6 flex flex-col gap-3 md:flex-row md:items-end md:justify-between">
    <div class="space-y-2">
      <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
        01 · Touch-to-Inference Native Path
      </p>
      <h1 class="text-3xl font-semibold tracking-tight text-foreground sm:text-5xl">
        Every frame &amp; kernel, stripped to the metal.
      </h1>
      <p class="max-w-2xl text-base text-muted-foreground">
        Draw directly on the canvas to watch how <code class="text-foreground">ndk-perf-base</code> moves raw touch
        samples from Kotlin through registered JNI, a dedicated Vulkan 1.3 thread, and a centroid-normalized 28×28 neural input.
      </p>
    </div>
  </div>

  <Frame>
    <FramePanel class="p-5 sm:p-6">
      <div class="grid gap-6 lg:grid-cols-[290px_1fr_240px]">
        <!-- Interactive Drawing Pad -->
        <div class="flex flex-col gap-3">
          <div class="flex items-center justify-between">
            <span class="text-sm font-medium text-foreground">Interactive ink pad</span>
            <div class="flex items-center gap-2 text-xs text-muted-foreground">
              <Switch bind:checked={unbuffered} aria-label="Toggle unbuffered touch dispatch" />
              <span class="font-mono">{unbuffered ? 'Unbuffered' : 'VSync 16ms'}</span>
            </div>
          </div>

          <div class="relative overflow-hidden rounded-xl border border-border bg-muted/40">
            <canvas
              bind:this={canvasEl}
              class="block aspect-square w-full cursor-crosshair touch-none"
              onpointerdown={onPointerDown}
              onpointermove={onPointerMove}
              onpointerup={onPointerUp}
              onpointercancel={onPointerUp}
              aria-label="Draw a digit to inspect the native pipeline"
            ></canvas>
          </div>

          <div class="flex flex-wrap items-center gap-1.5">
            <Button size="xs" variant="outline" onclick={() => drawPreset('8')}>Sample 8</Button>
            <Button size="xs" variant="outline" onclick={() => drawPreset('3')}>Sample 3</Button>
            <Button size="xs" variant="outline" onclick={() => drawPreset('5')}>Sample 5</Button>
            <Button size="xs" variant="ghost" onclick={clearCanvas} class="ml-auto">
              <RotateCcw class="size-3.5" />
              Clear
            </Button>
          </div>

          <div class="flex items-center justify-between text-xs text-muted-foreground font-mono tabular-nums">
            <span>{segments.length} segments</span>
            <span>{samplePoints.filter((p) => p.historical).length} historical sub-samples</span>
          </div>
        </div>

        <!-- Animated 5-Stage Native Dataflow Diagram -->
        <div class="flex flex-col justify-between gap-4 border-y border-border py-5 lg:border-x lg:border-y-0 lg:px-6 lg:py-0">
          <div class="flex items-baseline justify-between">
            <h2 class="text-sm font-semibold text-foreground">Live pipeline stages</h2>
            <span class="font-mono text-xs text-muted-foreground tabular-nums">
              {unbuffered ? 'Sub-frame dispatch (~4 ms)' : 'Batched VSync (~16.7 ms)'}
            </span>
          </div>

          <div class="relative flex flex-col gap-3">
            {#each stages as stage, i}
              {@const Icon = stage.icon}
              {@const isCurrent = activeStage === i}
              <button
                type="button"
                onclick={() => (activeStage = i)}
                class="group flex items-start gap-3.5 rounded-lg p-2.5 text-left transition-colors {isCurrent
                  ? 'bg-muted'
                  : 'hover:bg-muted/50'}"
              >
                <div
                  class="mt-0.5 flex size-8 shrink-0 items-center justify-center rounded-lg border transition-colors {isCurrent
                    ? 'border-foreground bg-foreground text-background'
                    : 'border-border bg-background text-muted-foreground'}"
                >
                  <Icon class="size-4" />
                </div>
                <div class="min-w-0 flex-1">
                  <div class="flex items-baseline justify-between gap-2">
                    <span class="text-sm font-semibold text-foreground">{stage.title}</span>
                    <span class="font-mono text-[11px] text-muted-foreground">{stage.file}</span>
                  </div>
                  <p class="mt-0.5 text-xs text-muted-foreground">{stage.detail}</p>
                  <div class="mt-2 h-0.5 w-full overflow-hidden rounded-full bg-border">
                    <div
                      class="h-full transition-all duration-300"
                      style:width={activeStage >= i ? '100%' : '0%'}
                      style:background={unbuffered ? '#0d9488' : '#ea580c'}
                    ></div>
                  </div>
                </div>
              </button>
            {/each}
          </div>
        </div>

        <!-- Live 28x28 Rasterizer Tensor -->
        <div class="flex flex-col justify-between gap-3">
          <div class="space-y-1">
            <div class="flex items-baseline justify-between">
              <span class="text-sm font-medium text-foreground">28×28 tensor input</span>
              <span class="font-mono text-xs text-muted-foreground tabular-nums">{activePixels}/784 px</span>
            </div>
            <p class="text-xs text-muted-foreground">
              Length-weighted ink centroid normalized into a 20×20 box (<code>digit_image.cpp</code>).
            </p>
          </div>

          <div class="mx-auto w-full max-w-[216px] overflow-hidden rounded-lg border border-border bg-muted/30 p-2">
            <svg viewBox="0 0 28 28" class="block aspect-square w-full" aria-label="Live 28 by 28 normalized digit tensor">
              {#each Array(GRID) as _, r}
                {#each Array(GRID) as __, c}
                  {@const v = raster28[r * GRID + c]}
                  {#if v > 0.02}
                    <rect
                      x={c}
                      y={r}
                      width="0.96"
                      height="0.96"
                      rx="0.12"
                      fill="currentColor"
                      opacity={v}
                    />
                  {/if}
                {/each}
              {/each}
              <rect
                x="4"
                y="4"
                width="20"
                height="20"
                fill="none"
                stroke="#0d9488"
                stroke-width="0.22"
                stroke-dasharray="0.8 0.6"
                opacity="0.7"
              />
            </svg>
          </div>

          <Separator />

          <div class="space-y-1.5 font-mono text-xs text-muted-foreground tabular-nums">
            <div class="flex justify-between">
              <span>Hidden layer</span>
              <span class="text-foreground">1 × 784 × 128</span>
            </div>
            <div class="flex justify-between">
              <span>Output scores</span>
              <span class="text-foreground">1 × 128 × 10</span>
            </div>
            <div class="flex justify-between">
              <span>Weights store</span>
              <span class="text-foreground">#embed .rodata</span>
            </div>
          </div>
        </div>
      </div>
    </FramePanel>
  </Frame>
</section>
