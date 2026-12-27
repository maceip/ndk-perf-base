<script lang="ts">
  import { onMount } from 'svelte';
  import * as THREE from 'three';
  import { Frame, FramePanel } from '#lib/components/ui/frame/index.js';
  import { Button } from '#lib/components/ui/button/index.js';
  import { Slider } from '#lib/components/ui/slider/index.js';
  import { Expand, Minimize2, RotateCcw } from '@lucide/svelte';

  interface CalloutSpec {
    id: string;
    title: string;
    subtitle: string;
    side: 'left' | 'right';
    href: string;
    ax: number;
    ay: number;
    lx: number;
    ly: number;
  }

  let cardEl = $state<HTMLDivElement | null>(null);
  let stageEl = $state<HTMLDivElement | null>(null);
  let canvasEl = $state<HTMLCanvasElement | null>(null);
  let webglError = $state(false);

  // User manual override vs scroll-driven parallax explosion
  let manualOverride = $state(false);
  let explodePct = $state(38);
  let hoveredPart = $state<string | null>(null);
  let stageSize = $state({ w: 900, h: 480 });

  let callouts = $state<CalloutSpec[]>([
    { id: 'adpf', title: 'ADPF HintSession', subtitle: '60–120 Hz frame pacing', side: 'left', href: '#adpf', ax: 400, ay: 120, lx: 150, ly: 88 },
    { id: 'compose', title: 'Jetpack Compose & UI', subtitle: 'Kotlin 2.5 · unbuffered touch', side: 'right', href: '#pipeline', ax: 500, ay: 150, lx: 750, ly: 102 },
    { id: 'jni', title: 'Registered JNI', subtitle: 'JNI_OnLoad · thread_local', side: 'left', href: '#pipeline', ax: 410, ay: 205, lx: 150, ly: 185 },
    { id: 'vulkan', title: 'Vulkan 1.3 GPU', subtitle: 'Pre-rotated SDF strokes', side: 'left', href: '#vulkan', ax: 360, ay: 270, lx: 150, ly: 282 },
    { id: 'simd', title: 'ARM64 NEON & SME2', subtitle: 'Register & ZA-tile matmul', side: 'right', href: '#simd', ax: 540, ay: 265, lx: 750, ly: 224 },
    { id: 'ndk', title: 'NDK r31 · C++20', subtitle: '-flto · C23 #embed · CMake 4', side: 'right', href: '#release', ax: 485, ay: 300, lx: 750, ly: 332 },
    { id: 'checks', title: '16 KB ELF & Checks', subtitle: 'native-checks Gradle plugin', side: 'left', href: '#release', ax: 420, ay: 375, lx: 150, ly: 382 }
  ]);

  let targetRotY = 0.22;
  let targetRotX = 0.08;
  let pointerTiltX = 0;
  let pointerTiltY = 0;

  function setManualExplode(pct: number) {
    manualOverride = true;
    explodePct = pct;
  }

  function resetView() {
    manualOverride = false;
    targetRotY = 0.22;
    targetRotX = 0.08;
    updateScrollExplode();
  }

  function updateScrollExplode() {
    if (manualOverride || !cardEl) return;
    const rect = cardEl.getBoundingClientRect();
    const vh = window.innerHeight || 900;
    // Start subtly separated (32%) at top of page, exploding smoothly to 100% as user scrolls down
    const scrolled = Math.max(0, Math.min(1, (vh * 0.42 - rect.top) / (vh * 0.62)));
    explodePct = Math.round(32 + scrolled * 68);
  }

  onMount(() => {
    if (!canvasEl || !stageEl) return;

    let renderer: THREE.WebGLRenderer;
    try {
      renderer = new THREE.WebGLRenderer({
        canvas: canvasEl,
        alpha: true,
        antialias: true,
        powerPreference: 'high-performance'
      });
    } catch {
      webglError = true;
      return;
    }

    renderer.outputColorSpace = THREE.SRGBColorSpace;
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.12;

    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera(34, 16 / 9, 0.1, 60);
    camera.position.set(0, 0.02, 8.6);

    // Procedural liquid-metal studio reflection environment via PMREMGenerator
    const pmrem = new THREE.PMREMGenerator(renderer);
    const envScene = new THREE.Scene();
    envScene.background = new THREE.Color('#0d1216');

    const stripMatWhite = new THREE.MeshBasicMaterial({ color: '#ffffff' });
    const stripMatSilver = new THREE.MeshBasicMaterial({ color: '#dbe7ec' });
    const stripMatEmerald = new THREE.MeshBasicMaterial({ color: '#5eead4' });
    const stripMatWarm = new THREE.MeshBasicMaterial({ color: '#f5f0e6' });

    const softboxes: [THREE.Vector3, THREE.Vector3, THREE.Vector3, THREE.MeshBasicMaterial][] = [
      [new THREE.Vector3(0, 8, 3), new THREE.Vector3(14, 0.2, 6), new THREE.Vector3(0, 0, 0), stripMatWhite],
      [new THREE.Vector3(-9, 3, 5), new THREE.Vector3(0.4, 9, 7), new THREE.Vector3(0, 0.35, 0), stripMatSilver],
      [new THREE.Vector3(9, 2, 4), new THREE.Vector3(0.4, 8, 6), new THREE.Vector3(0, -0.35, 0), stripMatWarm],
      [new THREE.Vector3(0, -6, 4), new THREE.Vector3(12, 0.4, 6), new THREE.Vector3(0, 0, 0), stripMatEmerald],
      [new THREE.Vector3(0, 2, -9), new THREE.Vector3(12, 6, 0.4), new THREE.Vector3(0, 0, 0), stripMatSilver]
    ];
    for (const [pos, scale, rot, mat] of softboxes) {
      const box = new THREE.Mesh(new THREE.BoxGeometry(1, 1, 1), mat);
      box.position.copy(pos);
      box.scale.copy(scale);
      box.rotation.set(rot.x, rot.y, rot.z);
      envScene.add(box);
    }
    const envRT = pmrem.fromScene(envScene, 0.035);
    scene.environment = envRT.texture;

    // Animated liquid-mercury shader backdrop plane behind the 3D mascot
    const bgUniforms = {
      uTime: { value: 0 },
      uExplode: { value: 0.38 },
      uPointer: { value: new THREE.Vector2(0, 0) }
    };
    const bgMat = new THREE.ShaderMaterial({
      uniforms: bgUniforms,
      depthWrite: false,
      depthTest: false,
      vertexShader: `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = vec4(position.xy, 0.999, 1.0);
        }
      `,
      fragmentShader: `
        uniform float uTime;
        uniform float uExplode;
        uniform vec2 uPointer;
        varying vec2 vUv;

        float wave(vec2 p, float t) {
          float w = sin(p.x * 3.2 + t * 0.55) * cos(p.y * 2.8 - t * 0.42);
          w += 0.5 * sin((p.x * 5.1 - p.y * 4.3) + t * 0.72);
          w += 0.25 * cos(length(p * 3.4) - t * 0.85);
          return w;
        }

        void main() {
          vec2 p = vUv * 2.0 - 1.0;
          p.x *= 1.75;
          p += uPointer * 0.14;
          float t = uTime;
          float h = wave(p, t);
          float hx = wave(p + vec2(0.03, 0.0), t);
          float hy = wave(p + vec2(0.0, 0.03), t);
          vec3 n = normalize(vec3((h - hx) * 4.5, (h - hy) * 4.5, 1.0));

          vec3 viewDir = normalize(vec3(0.0, 0.0, 1.0));
          vec3 refl = reflect(-viewDir, n);

          // Brushed dark liquid titanium with crisp silver/chrome specular ribbons (zero neon glow)
          float band = smoothstep(-0.35, 0.85, sin(refl.x * 4.2 + refl.y * 2.4 + t * 0.25));
          float spec = pow(max(dot(n, normalize(vec3(0.45, 0.65, 0.9))), 0.0), 14.0);
          float rim = pow(max(dot(n, normalize(vec3(-0.6, -0.35, 0.8))), 0.0), 8.0);

          vec3 base = vec3(0.068, 0.084, 0.096);
          vec3 mercury = vec3(0.185, 0.222, 0.244);
          vec3 highlight = vec3(0.46, 0.54, 0.57);
          vec3 emeraldTint = vec3(0.11, 0.25, 0.22);

          vec3 col = mix(base, mercury, band * 0.78);
          col = mix(col, emeraldTint, (0.22 + 0.18 * uExplode) * rim);
          col += highlight * spec * 0.44;

          // Gentle studio vignette toward edges for text legibility
          float vig = 1.0 - smoothstep(0.55, 1.85, length(p * vec2(0.68, 0.92)));
          col *= mix(0.62, 1.05, vig);

          gl_FragColor = vec4(col, 1.0);
        }
      `
    });
    const bgQuad = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), bgMat);
    bgQuad.frustumCulled = false;
    bgQuad.renderOrder = -10;
    scene.add(bgQuad);

    // Studio directional lights
    const keyLight = new THREE.DirectionalLight('#ffffff', 2.2);
    keyLight.position.set(5, 7, 8);
    const rimLight = new THREE.DirectionalLight('#cbd5e1', 1.35);
    rimLight.position.set(-6, 3, -5);
    const bounceLight = new THREE.DirectionalLight('#6ee7b7', 0.65);
    bounceLight.position.set(0, -5, 4);
    scene.add(keyLight, rimLight, bounceLight);

    // Liquid-metal physical materials
    const androidLiquidMat = new THREE.MeshPhysicalMaterial({
      color: new THREE.Color('#32c97a'),
      metalness: 0.88,
      roughness: 0.12,
      clearcoat: 1.0,
      clearcoatRoughness: 0.06,
      envMapIntensity: 1.65
    });

    const chromeMat = new THREE.MeshPhysicalMaterial({
      color: new THREE.Color('#e2e8f0'),
      metalness: 0.98,
      roughness: 0.07,
      clearcoat: 1.0,
      clearcoatRoughness: 0.04,
      envMapIntensity: 1.85
    });

    const titaniumCoreMat = new THREE.MeshPhysicalMaterial({
      color: new THREE.Color('#1f2933'),
      metalness: 0.92,
      roughness: 0.22,
      clearcoat: 0.6,
      envMapIntensity: 1.4
    });

    const obsidianEyeMat = new THREE.MeshPhysicalMaterial({
      color: new THREE.Color('#090d10'),
      metalness: 0.2,
      roughness: 0.08,
      clearcoat: 1.0
    });

    // Root mascot rig
    const root = new THREE.Group();
    root.position.y = 0.05;
    scene.add(root);

    // 1. Antennae group (ADPF HintSession)
    const antennaeGroup = new THREE.Group();
    const antGeo = new THREE.CapsuleGeometry(0.055, 0.34, 12, 20);
    const leftAnt = new THREE.Mesh(antGeo, androidLiquidMat);
    leftAnt.position.set(-0.46, 1.06, 0);
    leftAnt.rotation.z = 0.44;
    const rightAnt = new THREE.Mesh(antGeo, androidLiquidMat);
    rightAnt.position.set(0.46, 1.06, 0);
    rightAnt.rotation.z = -0.44;
    antennaeGroup.add(leftAnt, rightAnt);
    root.add(antennaeGroup);

    // 2. Head dome group (Jetpack Compose & UI)
    const headGroup = new THREE.Group();
    const domeGeo = new THREE.SphereGeometry(0.94, 48, 28, 0, Math.PI * 2, 0, Math.PI / 2);
    const dome = new THREE.Mesh(domeGeo, androidLiquidMat);
    const headCap = new THREE.Mesh(new THREE.CircleGeometry(0.94, 48), chromeMat);
    headCap.rotation.x = Math.PI / 2;
    const eyeGeo = new THREE.SphereGeometry(0.115, 24, 16);
    const leftEye = new THREE.Mesh(eyeGeo, obsidianEyeMat);
    leftEye.position.set(-0.37, 0.44, 0.78);
    const rightEye = new THREE.Mesh(eyeGeo, obsidianEyeMat);
    rightEye.position.set(0.37, 0.44, 0.78);
    headGroup.add(dome, headCap, leftEye, rightEye);
    headGroup.position.set(0, 0.16, 0);
    root.add(headGroup);

    // 3. Machined Chrome JNI Collar Ring (Registered JNI)
    const jniGroup = new THREE.Group();
    const jniRing = new THREE.Mesh(new THREE.TorusGeometry(0.70, 0.09, 20, 48), chromeMat);
    jniRing.rotation.x = Math.PI / 2;
    const jniInner = new THREE.Mesh(new THREE.CylinderGeometry(0.56, 0.56, 0.14, 32), titaniumCoreMat);
    jniGroup.add(jniRing, jniInner);
    jniGroup.position.set(0, 0.04, 0);
    root.add(jniGroup);

    // 4. Torso outer liquid shell + inner NDK C++20 Silicon Core
    const torsoShell = new THREE.Group();
    const torsoCyl = new THREE.Mesh(new THREE.CylinderGeometry(0.94, 0.94, 1.18, 48, 1, false), androidLiquidMat);
    const torsoBottom = new THREE.Mesh(new THREE.TorusGeometry(0.76, 0.18, 20, 48), androidLiquidMat);
    torsoBottom.rotation.x = Math.PI / 2;
    torsoBottom.position.y = -0.58;
    const torsoBaseCap = new THREE.Mesh(new THREE.CircleGeometry(0.76, 48), androidLiquidMat);
    torsoBaseCap.rotation.x = Math.PI / 2;
    torsoBaseCap.position.y = -0.76;
    torsoShell.add(torsoCyl, torsoBottom, torsoBaseCap);
    torsoShell.position.set(0, -0.66, 0);
    root.add(torsoShell);

    const ndkCore = new THREE.Group();
    const dieBody = new THREE.Mesh(new THREE.BoxGeometry(0.86, 0.86, 0.34), titaniumCoreMat);
    const dieFrame = new THREE.Mesh(new THREE.BoxGeometry(0.94, 0.94, 0.24), chromeMat);
    const dieCenter = new THREE.Mesh(new THREE.BoxGeometry(0.42, 0.42, 0.40), androidLiquidMat);
    ndkCore.add(dieFrame, dieBody, dieCenter);
    ndkCore.position.set(0, -0.64, 0);
    root.add(ndkCore);

    // 5. Left Arm (Vulkan 1.3 GPU) & 6. Right Arm (ARM64 NEON & SME2)
    const armGeo = new THREE.CapsuleGeometry(0.21, 0.78, 16, 28);
    const leftArm = new THREE.Mesh(armGeo, androidLiquidMat);
    leftArm.position.set(-1.24, -0.62, 0);
    root.add(leftArm);

    const rightArm = new THREE.Mesh(armGeo, androidLiquidMat);
    rightArm.position.set(1.24, -0.62, 0);
    root.add(rightArm);

    // 7. Legs Base (16 KB ELF & native-checks)
    const legsGroup = new THREE.Group();
    const legGeo = new THREE.CapsuleGeometry(0.21, 0.56, 16, 28);
    const leftLeg = new THREE.Mesh(legGeo, chromeMat);
    leftLeg.position.set(-0.42, 0, 0);
    const rightLeg = new THREE.Mesh(legGeo, chromeMat);
    rightLeg.position.set(0.42, 0, 0);
    legsGroup.add(leftLeg, rightLeg);
    legsGroup.position.set(0, -1.60, 0);
    root.add(legsGroup);

    // Part anchor offsets in local group space for exact 3D-to-2D callout projection
    const anchors: Record<string, { obj: THREE.Object3D; local: THREE.Vector3 }> = {
      adpf: { obj: antennaeGroup, local: new THREE.Vector3(-0.56, 1.24, 0) },
      compose: { obj: headGroup, local: new THREE.Vector3(0.72, 0.52, 0.22) },
      jni: { obj: jniGroup, local: new THREE.Vector3(-0.74, 0.02, 0.15) },
      vulkan: { obj: leftArm, local: new THREE.Vector3(-0.20, 0.05, 0.12) },
      simd: { obj: rightArm, local: new THREE.Vector3(0.20, 0.10, 0.12) },
      ndk: { obj: ndkCore, local: new THREE.Vector3(0.48, -0.05, 0.22) },
      checks: { obj: legsGroup, local: new THREE.Vector3(-0.56, -0.18, 0.12) }
    };

    function resize() {
      if (!stageEl) return;
      const w = Math.max(300, stageEl.clientWidth);
      const h = Math.max(360, stageEl.clientHeight);
      stageSize = { w, h };
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
      renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
      renderer.setSize(w, h, false);
    }

    resize();
    const ro = new ResizeObserver(resize);
    ro.observe(stageEl);

    // Scroll parallax explosion listener
    updateScrollExplode();
    window.addEventListener('scroll', updateScrollExplode, { passive: true });

    // Pointer drag-orbit + subtle parallax tilt
    let dragging = false;
    let lastX = 0;
    let lastY = 0;

    const onDown = (e: PointerEvent) => {
      dragging = true;
      lastX = e.clientX;
      lastY = e.clientY;
      canvasEl?.setPointerCapture(e.pointerId);
    };
    const onMove = (e: PointerEvent) => {
      if (!stageEl) return;
      const rect = stageEl.getBoundingClientRect();
      pointerTiltX = ((e.clientX - rect.left) / rect.width - 0.5) * 2;
      pointerTiltY = ((e.clientY - rect.top) / rect.height - 0.5) * 2;
      if (dragging) {
        targetRotY += (e.clientX - lastX) * 0.011;
        targetRotX = Math.max(-0.55, Math.min(0.65, targetRotX + (e.clientY - lastY) * 0.008));
        lastX = e.clientX;
        lastY = e.clientY;
      }
    };
    const onUp = () => {
      dragging = false;
    };
    const onLeave = () => {
      dragging = false;
      pointerTiltX = 0;
      pointerTiltY = 0;
    };

    canvasEl.addEventListener('pointerdown', onDown);
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    stageEl.addEventListener('pointerleave', onLeave);

    let raf = 0;
    let explodeCur = explodePct / 100;
    let rotY = targetRotY;
    let rotX = targetRotX;
    let t0 = performance.now();
    const proj = new THREE.Vector3();

    function tick(now: number) {
      raf = requestAnimationFrame(tick);
      const t = (now - t0) * 0.001;
      const targetE = explodePct / 100;
      explodeCur += (targetE - explodeCur) * 0.12;

      const e = explodeCur;
      // Smooth parallax camera dolly-out as the mascot explodes so all parts stay framed
      const baseZ = stageSize.w < 640 ? 11.4 : 9.3;
      camera.position.z = baseZ + e * 2.15;
      camera.position.y = -0.28 + e * 0.06;

      // Smooth spring orbit + gentle floating idle sway
      rotY += (targetRotY + pointerTiltX * 0.24 - rotY) * 0.08;
      rotX += (targetRotX + pointerTiltY * 0.14 - rotX) * 0.08;

      root.rotation.y = rotY + Math.sin(t * 0.55) * 0.08;
      root.rotation.x = rotX + Math.sin(t * 0.42) * 0.025;
      root.position.y = -0.06 + Math.sin(t * 1.1) * 0.04;

      // Explode each sculpted part along clean architectural axes
      antennaeGroup.position.set(0, e * 0.62, 0);
      leftAnt.position.x = -0.46 - e * 0.22;
      rightAnt.position.x = 0.46 + e * 0.22;

      headGroup.position.set(0, 0.16 + e * 0.46, e * 0.08);
      jniGroup.position.set(0, 0.04 + e * 0.16, e * 0.12);
      jniGroup.rotation.y = t * 0.45 * e;

      torsoShell.position.set(0, -0.66 - e * 0.04, -e * 0.44);
      torsoShell.scale.setScalar(1 - e * 0.05);
      ndkCore.position.set(0, -0.64 - e * 0.02, e * 0.52);
      ndkCore.rotation.y = Math.sin(t * 0.8) * 0.16 * e;

      leftArm.position.set(-1.24 - e * 0.72, -0.62 + e * 0.10, e * 0.18);
      leftArm.rotation.z = e * 0.24;

      rightArm.position.set(1.24 + e * 0.72, -0.62 + e * 0.16, e * 0.18);
      rightArm.rotation.z = -e * 0.24;

      legsGroup.position.set(0, -1.60 - e * 0.46, 0);
      leftLeg.position.x = -0.42 - e * 0.18;
      rightLeg.position.x = 0.42 + e * 0.18;

      // Animate liquid metal backdrop uniforms
      bgUniforms.uTime.value = t;
      bgUniforms.uExplode.value = e;
      bgUniforms.uPointer.value.set(pointerTiltX, -pointerTiltY);

      root.updateMatrixWorld(true);
      renderer.render(scene, camera);

      // Project every part's moving 3D anchor onto the 2D SVG callout layer
      const w = stageSize.w;
      const h = stageSize.h;
      const marginL = Math.max(175, Math.min(255, w * 0.235));
      const marginR = w - marginL;
      const leftSlots = [0.20, 0.41, 0.63, 0.84];
      const rightSlots = [0.23, 0.51, 0.78];
      let li = 0;
      let ri = 0;

      for (let i = 0; i < callouts.length; i++) {
        const c = callouts[i];
        const a = anchors[c.id];
        proj.copy(a.local).applyMatrix4(a.obj.matrixWorld).project(camera);
        const ax = (proj.x * 0.5 + 0.5) * w;
        const ay = (-proj.y * 0.5 + 0.5) * h;

        const baseY = (c.side === 'left' ? leftSlots[li++] : rightSlots[ri++]) * h;
        const ly = baseY * 0.66 + ay * 0.34;
        const lx = c.side === 'left' ? marginL : marginR;

        c.ax = ax;
        c.ay = ay;
        c.lx = lx;
        c.ly = Math.max(66, Math.min(h - 48, ly));
      }
    }

    raf = requestAnimationFrame(tick);

    return () => {
      cancelAnimationFrame(raf);
      ro.disconnect();
      window.removeEventListener('scroll', updateScrollExplode);
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
      canvasEl?.removeEventListener('pointerdown', onDown);
      stageEl?.removeEventListener('pointerleave', onLeave);
      envRT.dispose();
      pmrem.dispose();
      renderer.dispose();
    };
  });
</script>

<div bind:this={cardEl} class="my-6">
  <Frame>
    <FramePanel class="overflow-hidden p-0">
      <div
        bind:this={stageEl}
        class="relative h-[430px] w-full overflow-hidden bg-[#10161a] select-none sm:h-[490px]"
      >
        {#if webglError}
          <div class="flex h-full items-center justify-center p-8 text-center text-sm text-neutral-300">
            WebGL is unavailable in this browser. Scroll below to explore all five interactive optimization diagrams.
          </div>
        {:else}
          <canvas
            bind:this={canvasEl}
            class="block h-full w-full cursor-grab touch-pan-y active:cursor-grabbing"
            aria-label="Interactive 3D liquid metal Android mascot that explodes on scroll into NDK, Jetpack Compose, JNI, Vulkan, NEON, SME2, and ADPF layers"
          ></canvas>

          <!-- Moving SVG Hairline Leader Callouts (zero pills, zero chips, zero boxes) -->
          <svg
            viewBox="0 0 {stageSize.w} {stageSize.h}"
            class="pointer-events-none absolute inset-0 hidden h-full w-full md:block"
            aria-hidden="true"
          >
            {#each callouts as c}
              {@const bendX = c.side === 'left' ? c.lx + 24 : c.lx - 24}
              {@const isHov = hoveredPart === c.id}
              {@const vis = Math.min(1, 0.65 + (explodePct / 100) * 0.35)}
              <g opacity={hoveredPart && !isHov ? vis * 0.38 : vis}>
                <polyline
                  points="{c.ax.toFixed(1)},{c.ay.toFixed(1)} {bendX.toFixed(1)},{c.ly.toFixed(1)} {c.lx.toFixed(1)},{c.ly.toFixed(1)}"
                  fill="none"
                  stroke={isHov ? '#5eead4' : '#e2e8f0'}
                  stroke-width={isHov ? 1.6 : 1.1}
                  stroke-opacity={isHov ? 0.98 : 0.72}
                />
                <circle
                  cx={c.ax}
                  cy={c.ay}
                  r={isHov ? 4.2 : 3}
                  fill={isHov ? '#5eead4' : '#ffffff'}
                />
              </g>
            {/each}
          </svg>

          <!-- Interactive Moving Typographic Callouts (frameless text anchored to leader ends) -->
          <div class="pointer-events-none absolute inset-0 hidden md:block">
            {#each callouts as c}
              {@const isHov = hoveredPart === c.id}
              {@const vis = Math.min(1, 0.68 + (explodePct / 100) * 0.32)}
              <a
                href={c.href}
                onpointerenter={() => (hoveredPart = c.id)}
                onpointerleave={() => (hoveredPart = null)}
                style:left="{c.lx}px"
                style:top="{c.ly}px"
                style:opacity={hoveredPart && !isHov ? vis * 0.42 : vis}
                class="pointer-events-auto absolute -translate-y-1/2 leading-tight transition-colors {c.side === 'left'
                  ? '-translate-x-full pr-3 text-right'
                  : 'pl-3 text-left'}"
              >
                <span class="block text-sm font-semibold tracking-tight {isHov ? 'text-teal-300' : 'text-white'}">
                  {c.title}
                </span>
                <span class="block font-mono text-[11px] text-neutral-300">
                  {c.subtitle}
                </span>
              </a>
            {/each}
          </div>
        {/if}

        <!-- Subtle top-left interaction hint (plain typography, no pill/box) -->
        <div class="pointer-events-none absolute top-4 left-5 font-mono text-[11px] tracking-wide text-neutral-300/85">
          Scroll to explode · Drag to orbit 360°
        </div>
      </div>

      <!-- Clean Coss UI Control Strip -->
      <div class="flex flex-wrap items-center justify-between gap-4 border-t border-border bg-background px-5 py-3">
        <div class="flex min-w-[210px] flex-1 items-center gap-3">
          <span class="shrink-0 font-mono text-xs text-muted-foreground tabular-nums">
            Explode {explodePct}%
          </span>
          <Slider
            value={explodePct}
            onValueChange={(v) => setManualExplode(Array.isArray(v) ? v[0] : v)}
            min={0}
            max={100}
            step={1}
            class="max-w-xs"
          />
        </div>

        <div class="flex items-center gap-1.5">
          <Button size="xs" variant={explodePct < 15 ? 'default' : 'outline'} onclick={() => setManualExplode(0)}>
            <Minimize2 class="size-3.5" />
            Assemble
          </Button>
          <Button size="xs" variant={explodePct > 85 ? 'default' : 'outline'} onclick={() => setManualExplode(100)}>
            <Expand class="size-3.5" />
            Explode
          </Button>
          <Button size="xs" variant="ghost" onclick={resetView}>
            <RotateCcw class="size-3.5" />
            Sync scroll
          </Button>
        </div>
      </div>
    </FramePanel>
  </Frame>
</div>
