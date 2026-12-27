<script lang="ts">
  import { Frame, FramePanel } from '#lib/components/ui/frame/index.js';
  import { Button } from '#lib/components/ui/button/index.js';
  import { Slider } from '#lib/components/ui/slider/index.js';
  import { Switch } from '#lib/components/ui/switch/index.js';
  import { Separator } from '#lib/components/ui/separator/index.js';

  type Angle = 0 | 90 | 180 | 270;
  let angle = $state<Angle>(90);
  let useVulkan = $state(true);
  let radius = $state(3.2);

  // Endpoints in 18x14 magnified pixel grid
  const GW = 18;
  const GH = 14;
  let p0 = $state({ x: 4.5, y: 9.5 });
  let p1 = $state({ x: 13.5, y: 4.5 });
  let dragging = $state<'p0' | 'p1' | null>(null);
  let hoverCell = $state<{ r: number; c: number; cov: number; dist: number } | null>(null);
  let svgEl = $state<SVGSVGElement | null>(null);

  // Exact 2x2 to_clip pre-rotation matrix from app/src/main/cpp/renderer.cpp:434-449
  let matrix = $derived.by(() => {
    switch (angle) {
      case 0:
        return [
          ['2/W', '0'],
          ['0', '2/H']
        ];
      case 90:
        return [
          ['0', '−2/W'],
          ['2/H', '0']
        ];
      case 180:
        return [
          ['−2/W', '0'],
          ['0', '−2/H']
        ];
      case 270:
        return [
          ['0', '2/W'],
          ['−2/H', '0']
        ];
    }
  });

  // Exact vertex shader quad expansion from ink.vert (reach = radius + 1.0)
  let quad = $derived.by(() => {
    const dx = p1.x - p0.x;
    const dy = p1.y - p0.y;
    const len = Math.hypot(dx, dy);
    const ax = len > 0 ? dx / len : 1;
    const ay = len > 0 ? dy / len : 0;
    const px = -ay;
    const py = ax;
    const reach = radius + 1.0;
    const c0 = { x: p0.x - ax * reach - px * reach, y: p0.y - ay * reach - py * reach };
    const c1 = { x: p1.x + ax * reach - px * reach, y: p1.y + ay * reach - py * reach };
    const c2 = { x: p1.x + ax * reach + px * reach, y: p1.y + ay * reach + py * reach };
    const c3 = { x: p0.x - ax * reach + px * reach, y: p0.y - ay * reach + py * reach };
    return `${c0.x},${c0.y} ${c1.x},${c1.y} ${c2.x},${c2.y} ${c3.x},${c3.y}`;
  });

  // Exact fragment shader SDF coverage from ink.frag
  function cellMetrics(c: number, r: number) {
    const px = c + 0.5 - p0.x;
    const py = r + 0.5 - p0.y;
    const ax = p1.x - p0.x;
    const ay = p1.y - p0.y;
    const t = Math.max(0, Math.min(1, (px * ax + py * ay) / Math.max(ax * ax + ay * ay, 1e-6)));
    const dist = Math.hypot(px - t * ax, py - t * ay);
    const cov = Math.max(0, Math.min(1, radius + 0.5 - dist));
    return { dist, cov };
  }

  function svgCoords(e: PointerEvent) {
    const rect = svgEl!.getBoundingClientRect();
    return {
      x: Math.max(1.5, Math.min(GW - 1.5, ((e.clientX - rect.left) / rect.width) * GW)),
      y: Math.max(1.5, Math.min(GH - 1.5, ((e.clientY - rect.top) / rect.height) * GH))
    };
  }

  function onSvgMove(e: PointerEvent) {
    if (!dragging || !svgEl) return;
    const pt = svgCoords(e);
    if (dragging === 'p0') p0 = pt;
    else p1 = pt;
  }

  function onSvgUp() {
    dragging = null;
  }
</script>

<section id="vulkan" class="scroll-mt-20">
  <div class="mb-5 space-y-1.5">
    <p class="font-mono text-xs tracking-widest text-muted-foreground uppercase">
      03 · Vulkan 1.3 Dynamic Rendering &amp; Analytical SDF Ink
    </p>
    <h2 class="text-2xl font-semibold tracking-tight text-foreground sm:text-3xl">
      Zero compositor rotation &amp; one instanced draw call for every stroke
    </h2>
    <p class="max-w-3xl text-sm text-muted-foreground">
      Rotate the device to inspect the <code>preTransform</code> push-constant matrix in <code>renderer.cpp</code>, or
      drag the capsule endpoints to inspect exact per-pixel coverage computed by <code>ink.vert</code> and <code>ink.frag</code>.
    </p>
  </div>

  <Frame>
    <div class="grid gap-1 lg:grid-cols-2">
      <!-- Left Panel: Pre-Rotation & Pipeline Architecture -->
      <FramePanel class="flex flex-col justify-between gap-5 p-5">
        <div class="flex flex-wrap items-center justify-between gap-2">
          <div>
            <h3 class="text-sm font-semibold text-foreground">Swapchain Pre-Rotation</h3>
            <p class="text-xs text-muted-foreground">
              Draw directly in display coordinates so SurfaceFlinger skips full-screen rotation.
            </p>
          </div>
          <div class="flex items-center gap-2 text-xs">
            <Switch bind:checked={useVulkan} aria-label="Toggle Vulkan 1.3 vs CPU fallback" />
            <span class="font-mono text-foreground">{useVulkan ? 'Vulkan 1.3' : 'CPU Buffer'}</span>
          </div>
        </div>

        <div class="flex flex-wrap items-center gap-1.5">
          {#each [0, 90, 180, 270] as deg}
            <Button
              size="xs"
              variant={angle === deg ? 'default' : 'outline'}
              onclick={() => (angle = deg as Angle)}
            >
              {deg}°
            </Button>
          {/each}
        </div>

        <div class="grid items-center gap-4 sm:grid-cols-[1fr_170px]">
          <svg viewBox="0 0 260 175" class="w-full" aria-label="Device pre-rotation diagram">
            <!-- Phone body rotated smoothly -->
            <g transform="translate(88, 88) rotate({angle})">
              <rect
                x="-34"
                y="-58"
                width="68"
                height="116"
                rx="10"
                fill="none"
                stroke="currentColor"
                stroke-width="2"
              />
              <rect
                x="-28"
                y="-48"
                width="56"
                height="96"
                rx="5"
                fill={useVulkan ? '#0d9488' : '#ea580c'}
                opacity="0.14"
              />
              <!-- Drawn stroke inside framebuffer -->
              <path
                d="M -12 -18 C 14 -24, 16 4, -8 10 C 18 14, 14 34, -12 30"
                fill="none"
                stroke={useVulkan ? '#0d9488' : '#ea580c'}
                stroke-width="4"
                stroke-linecap="round"
              />
              <!-- Top speaker bar to show physical top of phone -->
              <rect x="-10" y="-53" width="20" height="2.5" rx="1.2" fill="currentColor" opacity="0.55" />
            </g>

            <!-- Direction arrow & compositor note -->
            <line x1="158" y1="88" x2="210" y2="88" stroke="currentColor" stroke-width="1.4" stroke-dasharray="4 3" opacity="0.5" />
            <polygon points="210,84 218,88 210,92" fill="currentColor" opacity="0.6" />
            <text x="160" y="70" font-size="10" font-family="IBM Plex Mono, monospace" fill="currentColor" opacity="0.7">
              {useVulkan ? 'preTransform' : 'ANativeWindow'}
            </text>
            <text x="160" y="108" font-size="10" font-family="IBM Plex Mono, monospace" fill={useVulkan ? '#0d9488' : '#ea580c'}>
              {useVulkan ? '0 extra pass' : 'CPU memcpy'}
            </text>
          </svg>

          <!-- Live to_clip push constant matrix -->
          <div class="rounded-lg border border-border bg-muted/40 p-3 font-mono text-xs">
            <div class="mb-2 text-[11px] text-muted-foreground">FrameConstants.to_clip</div>
            <div class="grid grid-cols-2 gap-1.5 text-center text-foreground tabular-nums">
              <div class="rounded bg-background px-2 py-1.5">{matrix[0][0]}</div>
              <div class="rounded bg-background px-2 py-1.5">{matrix[0][1]}</div>
              <div class="rounded bg-background px-2 py-1.5">{matrix[1][0]}</div>
              <div class="rounded bg-background px-2 py-1.5">{matrix[1][1]}</div>
            </div>
            <div class="mt-2.5 text-[11px] text-muted-foreground">
              {useVulkan ? 'vkCmdPushConstants (36 B)' : 'RGBA_8888 lock/post'}
            </div>
          </div>
        </div>

        <Separator />

        <div class="grid grid-cols-3 gap-3 font-mono text-xs">
          <div>
            <div class="text-muted-foreground">Render pass</div>
            <div class="mt-0.5 text-foreground">{useVulkan ? 'Dynamic 1.3' : 'Software loop'}</div>
          </div>
          <div>
            <div class="text-muted-foreground">Vertex upload</div>
            <div class="mt-0.5 text-foreground">{useVulkan ? 'Persistent map' : 'Direct span'}</div>
          </div>
          <div>
            <div class="text-muted-foreground">Draw call</div>
            <div class="mt-0.5 text-foreground">{useVulkan ? 'vkCmdDraw(4, N)' : 'Per-seg raster'}</div>
          </div>
        </div>
      </FramePanel>

      <!-- Right Panel: Interactive Analytical Capsule SDF Magnifier -->
      <FramePanel class="flex flex-col justify-between gap-4 p-5">
        <div class="flex flex-wrap items-center justify-between gap-2">
          <div>
            <h3 class="text-sm font-semibold text-foreground">Instanced SDF Capsule Shader</h3>
            <p class="text-xs text-muted-foreground">
              Drag either endpoint. One <code>vec4</code> expands into a 4-vertex strip with analytical AA.
            </p>
          </div>
          <span class="font-mono text-xs text-muted-foreground tabular-nums">
            16 bytes / segment
          </span>
        </div>

        <div class="space-y-1.5">
          <div class="flex justify-between text-xs">
            <span class="text-muted-foreground">Stroke radius (px)</span>
            <span class="font-mono text-foreground tabular-nums">{radius.toFixed(1)} px · quad reach {(radius + 1).toFixed(1)} px</span>
          </div>
          <Slider bind:value={radius} min={1.2} max={4.8} step={0.2} />
        </div>

        <div class="overflow-hidden rounded-xl border border-border bg-muted/30 p-2">
          <svg
            bind:this={svgEl}
            viewBox="0 0 {GW} {GH}"
            class="block w-full touch-none select-none"
            role="application"
            onpointermove={onSvgMove}
            onpointerup={onSvgUp}
            onpointerleave={() => { onSvgUp(); hoverCell = null; }}
            aria-label="Interactive pixel coverage diagram for ink.vert and ink.frag"
          >
            <!-- Pixel grid with exact ink.frag SDF coverage -->
            {#each Array(GH) as _, r}
              {#each Array(GW) as __, c}
                {@const m = cellMetrics(c, r)}
                <rect
                  x={c + 0.04}
                  y={r + 0.04}
                  width="0.92"
                  height="0.92"
                  rx="0.08"
                  fill={m.cov > 0 ? '#0d9488' : 'currentColor'}
                  opacity={m.cov > 0 ? 0.14 + m.cov * 0.78 : 0.05}
                  role="presentation"
                  onpointerenter={() => (hoverCell = { r, c, cov: m.cov, dist: m.dist })}
                />
              {/each}
            {/each}

            <!-- Tight bounding quad generated by ink.vert (4 vertices, triangle strip) -->
            <polygon
              points={quad}
              fill="none"
              stroke="#ea580c"
              stroke-width="0.14"
              stroke-dasharray="0.35 0.25"
            />

            <!-- Segment spine -->
            <line
              x1={p0.x}
              y1={p0.y}
              x2={p1.x}
              y2={p1.y}
              stroke="currentColor"
              stroke-width="0.11"
              opacity="0.7"
            />

            <!-- Draggable endpoints -->
            <circle
              cx={p0.x}
              cy={p0.y}
              r="0.58"
              fill="#ea580c"
              stroke="#ffffff"
              stroke-width="0.14"
              class="cursor-grab active:cursor-grabbing"
              role="slider"
              tabindex="0"
              aria-label="Drag start endpoint"
              aria-valuenow={Math.round(p0.x)}
              onpointerdown={(e) => { e.stopPropagation(); dragging = 'p0'; }}
            />
            <circle
              cx={p1.x}
              cy={p1.y}
              r="0.58"
              fill="#ea580c"
              stroke="#ffffff"
              stroke-width="0.14"
              class="cursor-grab active:cursor-grabbing"
              role="slider"
              tabindex="0"
              aria-label="Drag end endpoint"
              aria-valuenow={Math.round(p1.x)}
              onpointerdown={(e) => { e.stopPropagation(); dragging = 'p1'; }}
            />
          </svg>
        </div>

        <div class="flex items-center justify-between font-mono text-xs text-muted-foreground tabular-nums">
          {#if hoverCell}
            <span>
              px ({hoverCell.c},{hoverCell.r}) · d = {hoverCell.dist.toFixed(2)} · α = {hoverCell.cov.toFixed(2)}
            </span>
          {:else}
            <span>Hover any pixel to inspect ink.frag coverage</span>
          {/if}
          <span>clamp(r + 0.5 − d, 0, 1)</span>
        </div>
      </FramePanel>
    </div>
  </Frame>
</section>
