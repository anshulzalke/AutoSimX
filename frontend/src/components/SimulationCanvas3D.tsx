import React, { useEffect, useRef } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import type { SimulationSnapshot } from '../types';

export type CameraMode = 'orbit' | 'chase' | 'topdown';

interface Props {
  snapshot: SimulationSnapshot | null;
  terrain: string;
  weather: string;
  cameraMode: CameraMode;
}

// ---------------------------------------------------------------------------
// Procedural Canvas Textures (zero external downloads, crisp PBR look)
// ---------------------------------------------------------------------------
function makeSoilTexture(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = 512;
  c.height = 512;
  const ctx = c.getContext('2d')!;
  ctx.fillStyle = '#9e824c';
  ctx.fillRect(0, 0, 512, 512);
  // Tilled furrows running horizontally along crop rows
  for (let y = 0; y < 512; y += 16) {
    ctx.fillStyle = '#7e6334';
    ctx.fillRect(0, y, 512, 6);
    ctx.fillStyle = '#b4975e';
    ctx.fillRect(0, y + 6, 512, 5);
  }
  // Fine soil grain
  for (let i = 0; i < 6500; i++) {
    ctx.fillStyle = i % 2 === 0 ? 'rgba(65,45,20,0.22)' : 'rgba(220,200,150,0.16)';
    ctx.fillRect(Math.random() * 512, Math.random() * 512, 2, 2);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
  tex.repeat.set(16, 16);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function makeAsphaltTexture(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = 512;
  c.height = 512;
  const ctx = c.getContext('2d')!;
  ctx.fillStyle = '#3f4650';
  ctx.fillRect(0, 0, 512, 512);
  for (let i = 0; i < 12000; i++) {
    const shade = 45 + Math.floor(Math.random() * 48);
    ctx.fillStyle = `rgba(${shade},${shade + 2},${shade + 6},0.28)`;
    ctx.fillRect(Math.random() * 512, Math.random() * 512, 2, 2);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
  tex.repeat.set(10, 2);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function makeGrassTexture(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = 512;
  c.height = 512;
  const ctx = c.getContext('2d')!;
  ctx.fillStyle = '#6f8f4b';
  ctx.fillRect(0, 0, 512, 512);
  for (let i = 0; i < 9000; i++) {
    ctx.fillStyle = i % 3 === 0 ? 'rgba(85,120,55,0.32)' : 'rgba(155,175,95,0.22)';
    ctx.fillRect(Math.random() * 512, Math.random() * 512, 3, 3);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
  tex.repeat.set(14, 14);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function makeSkyTexture(isNight: boolean, isFog: boolean): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = 16;
  c.height = 256;
  const ctx = c.getContext('2d')!;
  const grad = ctx.createLinearGradient(0, 0, 0, 256);
  if (isNight) {
    grad.addColorStop(0, '#0f172a');
    grad.addColorStop(0.6, '#1e293b');
    grad.addColorStop(1, '#334155');
  } else if (isFog) {
    grad.addColorStop(0, '#cbd5e1');
    grad.addColorStop(0.55, '#e2e8f0');
    grad.addColorStop(1, '#cbd5e1');
  } else {
    grad.addColorStop(0, '#4a90d9');
    grad.addColorStop(0.45, '#8ec5f0');
    grad.addColorStop(0.85, '#dceeff');
    grad.addColorStop(1, '#efe7d6');
  }
  ctx.fillStyle = grad;
  ctx.fillRect(0, 0, 16, 256);
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

// ---------------------------------------------------------------------------
// Realistic Multi-Part Vehicle & Landmark Builders
// ---------------------------------------------------------------------------
interface VehicleRig {
  group: THREE.Group;
  wheels: THREE.Mesh[];
  brakeLights: THREE.Mesh[];
  isTractor: boolean;
}

function buildRealisticTractor(bodyColorHex: number, rimColorHex: number): VehicleRig {
  const group = new THREE.Group();
  const wheels: THREE.Mesh[] = [];

  const bodyMat = new THREE.MeshStandardMaterial({ color: bodyColorHex, roughness: 0.35, metalness: 0.25 });
  const darkMat = new THREE.MeshStandardMaterial({ color: 0x1f2937, roughness: 0.75, metalness: 0.35 });
  const glassMat = new THREE.MeshStandardMaterial({ color: 0x93c5fd, roughness: 0.1, metalness: 0.85, transparent: true, opacity: 0.72 });
  const rimMat = new THREE.MeshStandardMaterial({ color: rimColorHex, roughness: 0.35, metalness: 0.4 });
  const tireMat = new THREE.MeshStandardMaterial({ color: 0x18181b, roughness: 0.95 });

  // Lower chassis
  const chassis = new THREE.Mesh(new THREE.BoxGeometry(3.8, 0.55, 1.45), darkMat);
  chassis.position.set(0, 0.78, 0);
  chassis.castShadow = true;
  group.add(chassis);

  // Hood / engine bonnet (contoured)
  const hood = new THREE.Mesh(new THREE.BoxGeometry(2.15, 0.95, 1.25), bodyMat);
  hood.position.set(0.95, 1.48, 0);
  hood.castShadow = true;
  group.add(hood);

  // Front grille
  const grille = new THREE.Mesh(new THREE.BoxGeometry(0.12, 0.72, 1.05), darkMat);
  grille.position.set(2.04, 1.45, 0);
  group.add(grille);

  // Headlights
  const hlMat = new THREE.MeshStandardMaterial({ color: 0xfef08a, emissive: 0xfde047, emissiveIntensity: 0.9 });
  for (const z of [-0.42, 0.42]) {
    const hl = new THREE.Mesh(new THREE.BoxGeometry(0.08, 0.18, 0.24), hlMat);
    hl.position.set(2.06, 1.72, z);
    group.add(hl);
  }

  // Cab frame & glass
  const cabGlass = new THREE.Mesh(new THREE.BoxGeometry(1.55, 1.45, 1.5), glassMat);
  cabGlass.position.set(-0.75, 2.15, 0);
  cabGlass.castShadow = true;
  group.add(cabGlass);

  const roof = new THREE.Mesh(new THREE.BoxGeometry(1.75, 0.18, 1.68), bodyMat);
  roof.position.set(-0.75, 2.96, 0);
  roof.castShadow = true;
  group.add(roof);

  // Amber autonomy beacon
  const beacon = new THREE.Mesh(
    new THREE.CylinderGeometry(0.1, 0.12, 0.22, 10),
    new THREE.MeshStandardMaterial({ color: 0xf59e0b, emissive: 0xf59e0b, emissiveIntensity: 0.9 })
  );
  beacon.position.set(-0.65, 3.16, 0);
  group.add(beacon);

  // Vertical exhaust pipe
  const exhaust = new THREE.Mesh(new THREE.CylinderGeometry(0.07, 0.08, 1.45, 8), darkMat);
  exhaust.position.set(0.32, 2.35, -0.78);
  exhaust.castShadow = true;
  group.add(exhaust);

  // Rear tank & sprayer boom (inspired by Reference 2!)
  const tank = new THREE.Mesh(
    new THREE.CylinderGeometry(0.55, 0.55, 1.3, 12),
    new THREE.MeshStandardMaterial({ color: 0xd6d3d1, roughness: 0.55 })
  );
  tank.rotation.x = Math.PI / 2;
  tank.position.set(-2.05, 1.55, 0);
  tank.castShadow = true;
  group.add(tank);

  const boom = new THREE.Mesh(
    new THREE.BoxGeometry(0.14, 0.14, 10.5),
    new THREE.MeshStandardMaterial({ color: 0x7c2d12, roughness: 0.65, metalness: 0.5 })
  );
  boom.position.set(-2.45, 1.25, 0);
  boom.castShadow = true;
  group.add(boom);

  // Wheels: huge rear + smaller front with colored rims
  const rearTireGeo = new THREE.CylinderGeometry(0.92, 0.92, 0.52, 20);
  rearTireGeo.rotateX(Math.PI / 2);
  const rearRimGeo = new THREE.CylinderGeometry(0.5, 0.5, 0.55, 14);
  rearRimGeo.rotateX(Math.PI / 2);
  const frontTireGeo = new THREE.CylinderGeometry(0.56, 0.56, 0.36, 18);
  frontTireGeo.rotateX(Math.PI / 2);
  const frontRimGeo = new THREE.CylinderGeometry(0.3, 0.3, 0.39, 12);
  frontRimGeo.rotateX(Math.PI / 2);

  for (const z of [-1.05, 1.05]) {
    const rt = new THREE.Mesh(rearTireGeo, tireMat);
    rt.position.set(-1.12, 0.92, z);
    rt.castShadow = true;
    const rr = new THREE.Mesh(rearRimGeo, rimMat);
    rt.add(rr);
    group.add(rt);
    wheels.push(rt);
  }
  for (const z of [-0.9, 0.9]) {
    const ft = new THREE.Mesh(frontTireGeo, tireMat);
    ft.position.set(1.38, 0.56, z);
    ft.castShadow = true;
    const fr = new THREE.Mesh(frontRimGeo, rimMat);
    ft.add(fr);
    group.add(ft);
    wheels.push(ft);
  }

  return { group, wheels, brakeLights: [], isTractor: true };
}

function buildRealisticCar(colorHex: number): VehicleRig {
  const group = new THREE.Group();
  const wheels: THREE.Mesh[] = [];
  const brakeLights: THREE.Mesh[] = [];

  const bodyMat = new THREE.MeshStandardMaterial({ color: colorHex, roughness: 0.25, metalness: 0.55 });
  const glassMat = new THREE.MeshStandardMaterial({ color: 0x1e293b, roughness: 0.08, metalness: 0.9 });
  const tireMat = new THREE.MeshStandardMaterial({ color: 0x111827, roughness: 0.95 });
  const rimMat = new THREE.MeshStandardMaterial({ color: 0xe2e8f0, roughness: 0.2, metalness: 0.8 });

  const lower = new THREE.Mesh(new THREE.BoxGeometry(4.45, 0.72, 1.88), bodyMat);
  lower.position.y = 0.68;
  lower.castShadow = true;
  group.add(lower);

  const cabin = new THREE.Mesh(new THREE.BoxGeometry(2.25, 0.66, 1.6), glassMat);
  cabin.position.set(-0.22, 1.32, 0);
  cabin.castShadow = true;
  group.add(cabin);

  const roof = new THREE.Mesh(new THREE.BoxGeometry(1.75, 0.12, 1.56), bodyMat);
  roof.position.set(-0.25, 1.68, 0);
  group.add(roof);

  // Headlights
  const hlMat = new THREE.MeshStandardMaterial({ color: 0xfef9c3, emissive: 0xfef08a, emissiveIntensity: 0.9 });
  for (const z of [-0.66, 0.66]) {
    const hl = new THREE.Mesh(new THREE.BoxGeometry(0.1, 0.16, 0.34), hlMat);
    hl.position.set(2.22, 0.76, z);
    group.add(hl);
  }

  // Brake taillights
  for (const z of [-0.66, 0.66]) {
    const blMat = new THREE.MeshStandardMaterial({ color: 0x991b1b, emissive: 0xef4444, emissiveIntensity: 0.35 });
    const bl = new THREE.Mesh(new THREE.BoxGeometry(0.08, 0.16, 0.38), blMat);
    bl.position.set(-2.22, 0.78, z);
    group.add(bl);
    brakeLights.push(bl);
  }

  const wheelGeo = new THREE.CylinderGeometry(0.36, 0.36, 0.28, 16);
  wheelGeo.rotateX(Math.PI / 2);
  const rimGeo = new THREE.CylinderGeometry(0.2, 0.2, 0.3, 10);
  rimGeo.rotateX(Math.PI / 2);
  for (const [x, z] of [[1.35, 0.95], [1.35, -0.95], [-1.35, 0.95], [-1.35, -0.95]]) {
    const w = new THREE.Mesh(wheelGeo, tireMat);
    w.position.set(x, 0.36, z);
    w.castShadow = true;
    w.add(new THREE.Mesh(rimGeo, rimMat));
    group.add(w);
    wheels.push(w);
  }

  return { group, wheels, brakeLights, isTractor: false };
}

function buildTree(scale = 1.0): THREE.Group {
  const g = new THREE.Group();
  const trunk = new THREE.Mesh(
    new THREE.CylinderGeometry(0.22 * scale, 0.32 * scale, 2.2 * scale, 8),
    new THREE.MeshStandardMaterial({ color: 0x6b4423, roughness: 0.95 })
  );
  trunk.position.y = 1.1 * scale;
  trunk.castShadow = true;
  g.add(trunk);

  const leafMat1 = new THREE.MeshStandardMaterial({ color: 0x3b6e22, roughness: 0.85 });
  const leafMat2 = new THREE.MeshStandardMaterial({ color: 0x4d842c, roughness: 0.85 });
  const clusters: [number, number, number, number][] = [
    [0, 3.0, 0, 1.5],
    [0.85, 2.5, 0.4, 1.0],
    [-0.75, 2.6, -0.45, 1.05],
    [0.2, 3.8, -0.2, 0.95]
  ];
  clusters.forEach(([x, y, z, r], i) => {
    const f = new THREE.Mesh(new THREE.DodecahedronGeometry(r * scale, 1), i % 2 === 0 ? leafMat1 : leafMat2);
    f.position.set(x * scale, y * scale, z * scale);
    f.castShadow = true;
    g.add(f);
  });
  return g;
}

function buildRedBarn(): THREE.Group {
  const g = new THREE.Group();
  const wallMat = new THREE.MeshStandardMaterial({ color: 0x9b2c2c, roughness: 0.8 });
  const trimMat = new THREE.MeshStandardMaterial({ color: 0xf8fafc, roughness: 0.6 });
  const roofMat = new THREE.MeshStandardMaterial({ color: 0x334155, roughness: 0.85 });

  const base = new THREE.Mesh(new THREE.BoxGeometry(16, 7.5, 10), wallMat);
  base.position.y = 3.75;
  base.castShadow = true;
  base.receiveShadow = true;
  g.add(base);

  const roof = new THREE.Mesh(new THREE.ConeGeometry(10.5, 5.2, 4), roofMat);
  roof.rotation.y = Math.PI / 4;
  roof.scale.set(1.18, 1, 0.8);
  roof.position.y = 10.0;
  roof.castShadow = true;
  g.add(roof);

  // Double white barn door
  const door = new THREE.Mesh(new THREE.BoxGeometry(4.2, 4.4, 0.2), trimMat);
  door.position.set(0, 2.2, 5.05);
  g.add(door);

  // Silo
  const silo = new THREE.Mesh(
    new THREE.CylinderGeometry(2.6, 2.6, 14, 16),
    new THREE.MeshStandardMaterial({ color: 0xcbd5e1, roughness: 0.45, metalness: 0.5 })
  );
  silo.position.set(11.5, 7, 0);
  silo.castShadow = true;
  g.add(silo);
  const siloDome = new THREE.Mesh(
    new THREE.SphereGeometry(2.6, 16, 10, 0, Math.PI * 2, 0, Math.PI / 2),
    new THREE.MeshStandardMaterial({ color: 0x94a3b8, roughness: 0.35, metalness: 0.6 })
  );
  siloDome.position.set(11.5, 14, 0);
  g.add(siloDome);
  return g;
}

function buildObstacle(type: string, len: number, width: number): THREE.Group {
  const g = new THREE.Group();
  if (type === 'tree') {
    g.add(buildTree(0.95));
  } else if (type === 'rock') {
    const m = new THREE.Mesh(
      new THREE.DodecahedronGeometry(Math.max(len, width) * 0.48, 1),
      new THREE.MeshStandardMaterial({ color: 0x78716c, roughness: 0.92 })
    );
    m.scale.set(1.1, 0.72, 0.95);
    m.position.y = 0.65;
    m.castShadow = true;
    g.add(m);
  } else if (type === 'roadblock') {
    const m = new THREE.Mesh(
      new THREE.BoxGeometry(len, 1.05, width),
      new THREE.MeshStandardMaterial({ color: 0xea580c, roughness: 0.6 })
    );
    m.position.y = 0.52;
    m.castShadow = true;
    g.add(m);
    const stripe = new THREE.Mesh(
      new THREE.BoxGeometry(len * 0.95, 0.25, width + 0.04),
      new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: 0.5 })
    );
    stripe.position.y = 0.65;
    g.add(stripe);
  } else if (type === 'pedestrian') {
    const torso = new THREE.Mesh(
      new THREE.CylinderGeometry(0.28, 0.32, 1.15, 10),
      new THREE.MeshStandardMaterial({ color: 0xf43f5e, roughness: 0.7 })
    );
    torso.position.y = 0.75;
    torso.castShadow = true;
    g.add(torso);
    const head = new THREE.Mesh(
      new THREE.SphereGeometry(0.22, 10, 10),
      new THREE.MeshStandardMaterial({ color: 0xfed7aa, roughness: 0.7 })
    );
    head.position.y = 1.55;
    g.add(head);
  } else {
    const box = new THREE.Mesh(
      new THREE.BoxGeometry(len, 1.4, width),
      new THREE.MeshStandardMaterial({ color: 0x64748b, roughness: 0.75 })
    );
    box.position.y = 0.7;
    box.castShadow = true;
    g.add(box);
  }
  return g;
}

// ---------------------------------------------------------------------------
// Component
// ---------------------------------------------------------------------------
export const SimulationCanvas3D: React.FC<Props> = ({ snapshot, terrain, weather, cameraMode }) => {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const camModeRef = useRef<CameraMode>(cameraMode);
  const primaryPosRef = useRef<{ x: number; z: number; heading: number }>({ x: 0, z: 0, heading: 0 });
  const envRef = useRef<{
    scene: THREE.Scene;
    sky: THREE.Mesh;
    agGroup: THREE.Group;
    roadGroup: THREE.Group;
    sun: THREE.DirectionalLight;
    hemi: THREE.HemisphereLight;
    vehicles: Map<string, VehicleRig>;
    obstacles: Map<number, THREE.Group>;
  } | null>(null);

  useEffect(() => {
    camModeRef.current = cameraMode;
  }, [cameraMode]);

  useEffect(() => {
    const container = containerRef.current;
    if (!container) return;

    const scene = new THREE.Scene();
    scene.background = new THREE.Color(0x8ec5f0);
    scene.fog = new THREE.FogExp2(0xdceeff, 0.0038);

    const camera = new THREE.PerspectiveCamera(
      46,
      container.clientWidth / Math.max(container.clientHeight, 1),
      0.5,
      600
    );
    camera.position.set(28, 32, 48);

    const renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: 'high-performance' });
    renderer.setSize(container.clientWidth, container.clientHeight);
    renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    renderer.shadowMap.enabled = true;
    renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.1;
    container.appendChild(renderer.domElement);

    const controls = new OrbitControls(camera, renderer.domElement);
    controls.enableDamping = true;
    controls.dampingFactor = 0.07;
    controls.maxPolarAngle = Math.PI / 2 - 0.05;
    controls.minDistance = 10;
    controls.maxDistance = 180;

    // Sky dome
    const sky = new THREE.Mesh(
      new THREE.SphereGeometry(280, 24, 16),
      new THREE.MeshBasicMaterial({ map: makeSkyTexture(false, false), side: THREE.BackSide, fog: false })
    );
    scene.add(sky);

    // Bright Daylight PBR Lighting
    const hemi = new THREE.HemisphereLight(0x87ceeb, 0x8b7355, 0.95);
    scene.add(hemi);

    const sun = new THREE.DirectionalLight(0xfff7e6, 2.0);
    sun.position.set(65, 95, 55);
    sun.castShadow = true;
    sun.shadow.mapSize.set(2048, 2048);
    sun.shadow.camera.near = 10;
    sun.shadow.camera.far = 260;
    const d = 75;
    sun.shadow.camera.left = -d;
    sun.shadow.camera.right = d;
    sun.shadow.camera.top = d;
    sun.shadow.camera.bottom = -d;
    sun.shadow.bias = -0.0005;
    scene.add(sun);

    // =========================================================================
    // AGRICULTURAL FIELD GROUP (Blender-style Reference 1 & 2)
    // =========================================================================
    const agGroup = new THREE.Group();
    const soilGround = new THREE.Mesh(
      new THREE.PlaneGeometry(260, 260),
      new THREE.MeshStandardMaterial({ map: makeSoilTexture(), roughness: 0.96 })
    );
    soilGround.rotation.x = -Math.PI / 2;
    soilGround.receiveShadow = true;
    agGroup.add(soilGround);

    // Crossing dirt farm tracks
    const dirtMat = new THREE.MeshStandardMaterial({ color: 0xc29e5a, roughness: 0.95 });
    const hTrack = new THREE.Mesh(new THREE.PlaneGeometry(220, 7.5), dirtMat);
    hTrack.rotation.x = -Math.PI / 2;
    hTrack.position.y = 0.03;
    hTrack.receiveShadow = true;
    agGroup.add(hTrack);
    const vTrack = new THREE.Mesh(new THREE.PlaneGeometry(7.5, 220), dirtMat);
    vTrack.rotation.x = -Math.PI / 2;
    vTrack.position.y = 0.03;
    vTrack.receiveShadow = true;
    agGroup.add(vTrack);

    // High-FPS InstancedMesh parallel green crop rows!
    const cropPositions: [number, number, number][] = [];
    for (let z = -56; z <= 56; z += 3.0) {
      if (Math.abs(z) < 5.5) continue; // dirt track gap
      for (let x = -56; x <= 56; x += 2.2) {
        if (Math.abs(x) < 5.5) continue;
        cropPositions.push([x + (Math.random() - 0.5) * 0.18, 0.34, z + (Math.random() - 0.5) * 0.18]);
      }
    }
    const cropGeo = new THREE.DodecahedronGeometry(0.46, 0);
    const cropMat = new THREE.MeshStandardMaterial({ color: 0x4d8b31, roughness: 0.88 });
    const cropMesh = new THREE.InstancedMesh(cropGeo, cropMat, cropPositions.length);
    cropMesh.castShadow = true;
    cropMesh.receiveShadow = true;
    const dummy = new THREE.Object3D();
    cropPositions.forEach(([x, y, z], i) => {
      dummy.position.set(x, y, z);
      const s = 0.85 + Math.random() * 0.38;
      dummy.scale.set(s * 1.15, s * 0.78, s * 1.0);
      dummy.rotation.y = Math.random() * Math.PI;
      dummy.updateMatrix();
      cropMesh.setMatrixAt(i, dummy.matrix);
    });
    agGroup.add(cropMesh);

    // Perimeter wooden post-and-rail fence
    const woodMat = new THREE.MeshStandardMaterial({ color: 0x7a5533, roughness: 0.92 });
    for (let p = -64; p <= 64; p += 8) {
      for (const side of [-64, 64]) {
        const post = new THREE.Mesh(new THREE.BoxGeometry(0.35, 1.5, 0.35), woodMat);
        post.position.set(p, 0.75, side);
        post.castShadow = true;
        agGroup.add(post);
        const post2 = post.clone();
        post2.position.set(side, 0.75, p);
        agGroup.add(post2);
      }
    }
    for (const y of [0.55, 1.1]) {
      for (const side of [-64, 64]) {
        const r1 = new THREE.Mesh(new THREE.BoxGeometry(128, 0.14, 0.14), woodMat);
        r1.position.set(0, y, side);
        agGroup.add(r1);
        const r2 = new THREE.Mesh(new THREE.BoxGeometry(0.14, 0.14, 128), woodMat);
        r2.position.set(side, y, 0);
        agGroup.add(r2);
      }
    }

    // Orchard border trees + Red barn landmark in background
    const agTrees: [number, number, number][] = [
      [-68, -45, 1.3], [-68, -22, 1.15], [-68, 12, 1.25], [-68, 38, 1.4],
      [-45, -70, 1.3], [-18, -70, 1.2], [22, -70, 1.35], [52, -70, 1.25],
      [68, -32, 1.3], [68, 18, 1.2], [68, 46, 1.15]
    ];
    for (const [x, z, sc] of agTrees) {
      const t = buildTree(sc);
      t.position.set(x, 0, z);
      agGroup.add(t);
    }
    const barn = buildRedBarn();
    barn.position.set(-28, 0, -82);
    agGroup.add(barn);
    scene.add(agGroup);

    // =========================================================================
    // CITY / ROAD INTERSECTION GROUP
    // =========================================================================
    const roadGroup = new THREE.Group();
    const grassGround = new THREE.Mesh(
      new THREE.PlaneGeometry(260, 260),
      new THREE.MeshStandardMaterial({ map: makeGrassTexture(), roughness: 0.96 })
    );
    grassGround.rotation.x = -Math.PI / 2;
    grassGround.receiveShadow = true;
    roadGroup.add(grassGround);

    const asphaltMat = new THREE.MeshStandardMaterial({ map: makeAsphaltTexture(), roughness: 0.85 });
    const hRoad = new THREE.Mesh(new THREE.PlaneGeometry(220, 10), asphaltMat);
    hRoad.rotation.x = -Math.PI / 2;
    hRoad.position.y = 0.04;
    hRoad.receiveShadow = true;
    roadGroup.add(hRoad);

    const vRoad = new THREE.Mesh(new THREE.PlaneGeometry(10, 220), asphaltMat);
    vRoad.rotation.x = -Math.PI / 2;
    vRoad.position.y = 0.04;
    vRoad.receiveShadow = true;
    roadGroup.add(vRoad);

    // Dashed lane centerlines & crosswalk zebra stripes
    const paintMat = new THREE.MeshBasicMaterial({ color: 0xf8fafc });
    const yellowMat = new THREE.MeshBasicMaterial({ color: 0xfacc15 });
    for (let i = -95; i <= 95; i += 7) {
      if (Math.abs(i) < 7) continue;
      const hd = new THREE.Mesh(new THREE.PlaneGeometry(3.2, 0.2), yellowMat);
      hd.rotation.x = -Math.PI / 2;
      hd.position.set(i, 0.06, 0);
      roadGroup.add(hd);
      const vd = new THREE.Mesh(new THREE.PlaneGeometry(0.2, 3.2), yellowMat);
      vd.rotation.x = -Math.PI / 2;
      vd.position.set(0, 0.06, i);
      roadGroup.add(vd);
    }
    for (const z of [-3.6, -2.1, -0.6, 0.9, 2.4, 3.9]) {
      for (const x of [-6.8, 6.8]) {
        const stripe = new THREE.Mesh(new THREE.PlaneGeometry(2.2, 0.55), paintMat);
        stripe.rotation.x = -Math.PI / 2;
        stripe.position.set(x, 0.06, z);
        roadGroup.add(stripe);
      }
      for (const zz of [-6.8, 6.8]) {
        const stripe = new THREE.Mesh(new THREE.PlaneGeometry(0.55, 2.2), paintMat);
        stripe.rotation.x = -Math.PI / 2;
        stripe.position.set(z, 0.06, zz);
        roadGroup.add(stripe);
      }
    }

    // 4-Corner Traffic Light Poles
    const poleMat = new THREE.MeshStandardMaterial({ color: 0x334155, metalness: 0.7, roughness: 0.4 });
    const corners: [number, number][] = [[-7.2, -7.2], [7.2, -7.2], [-7.2, 7.2], [7.2, 7.2]];
    corners.forEach(([cx, cz], idx) => {
      const pole = new THREE.Mesh(new THREE.CylinderGeometry(0.14, 0.16, 5.2, 8), poleMat);
      pole.position.set(cx, 2.6, cz);
      pole.castShadow = true;
      roadGroup.add(pole);

      const box = new THREE.Mesh(new THREE.BoxGeometry(0.55, 1.35, 0.55), poleMat);
      box.position.set(cx, 4.9, cz);
      roadGroup.add(box);

      const isGreen = idx % 2 === 0;
      const lamp = new THREE.Mesh(
        new THREE.SphereGeometry(0.18, 10, 10),
        new THREE.MeshBasicMaterial({ color: isGreen ? 0x22c55e : 0xef4444 })
      );
      lamp.position.set(cx, isGreen ? 4.52 : 5.25, cz + (cz > 0 ? -0.28 : 0.28));
      roadGroup.add(lamp);
    });

    // Roadside trees
    const roadTrees: [number, number][] = [
      [-18, -16], [18, -16], [-18, 16], [18, 16],
      [-38, -18], [38, -18], [-38, 18], [38, 18],
      [-18, -38], [18, -38], [-18, 38], [18, 38]
    ];
    for (const [x, z] of roadTrees) {
      const t = buildTree(1.05);
      t.position.set(x, 0, z);
      roadGroup.add(t);
    }
    scene.add(roadGroup);

    const vehicles = new Map<string, VehicleRig>();
    const obstacles = new Map<number, THREE.Group>();
    envRef.current = { scene, sky, agGroup, roadGroup, sun, hemi, vehicles, obstacles };

    let rafId = 0;
    const targetVec = new THREE.Vector3();
    const animate = () => {
      rafId = requestAnimationFrame(animate);
      const mode = camModeRef.current;
      const pp = primaryPosRef.current;

      if (mode === 'chase') {
        const backDist = 18;
        const desiredPos = new THREE.Vector3(
          pp.x - Math.cos(pp.heading) * backDist,
          10.5,
          pp.z + Math.sin(pp.heading) * backDist
        );
        camera.position.lerp(desiredPos, 0.08);
        targetVec.set(pp.x, 1.4, pp.z);
        controls.target.lerp(targetVec, 0.12);
      } else if (mode === 'topdown') {
        camera.position.lerp(new THREE.Vector3(0, 92, 0.1), 0.08);
        controls.target.lerp(new THREE.Vector3(0, 0, 0), 0.1);
      }

      controls.update();
      renderer.render(scene, camera);
    };
    animate();

    const onResize = () => {
      if (!container) return;
      camera.aspect = container.clientWidth / Math.max(container.clientHeight, 1);
      camera.updateProjectionMatrix();
      renderer.setSize(container.clientWidth, container.clientHeight);
    };
    window.addEventListener('resize', onResize);

    return () => {
      cancelAnimationFrame(rafId);
      window.removeEventListener('resize', onResize);
      controls.dispose();
      renderer.dispose();
      if (renderer.domElement.parentNode === container) container.removeChild(renderer.domElement);
    };
  }, []);

  // Toggle between Agricultural Field & Road scenes + Weather lighting
  useEffect(() => {
    const e = envRef.current;
    if (!e) return;
    const isAg = terrain === 'agricultural_field' || terrain === 'rough_terrain';
    e.agGroup.visible = isAg;
    e.roadGroup.visible = !isAg;

    const isNight = weather === 'night';
    const isFog = weather === 'fog' || terrain === 'low_visibility';
    const isRain = weather === 'rain';

    (e.sky.material as THREE.MeshBasicMaterial).map = makeSkyTexture(isNight, isFog);
    (e.sky.material as THREE.MeshBasicMaterial).needsUpdate = true;

    if (isNight) {
      e.sun.intensity = 0.45;
      e.hemi.intensity = 0.3;
      e.scene.fog = new THREE.FogExp2(0x1e293b, 0.009);
    } else if (isFog) {
      e.sun.intensity = 1.05;
      e.hemi.intensity = 0.9;
      e.scene.fog = new THREE.FogExp2(0xcbd5e1, 0.018);
    } else if (isRain) {
      e.sun.intensity = 1.15;
      e.hemi.intensity = 0.75;
      e.scene.fog = new THREE.FogExp2(0x94a3b8, 0.009);
    } else {
      e.sun.intensity = 2.0;
      e.hemi.intensity = 0.95;
      e.scene.fog = new THREE.FogExp2(0xdceeff, 0.0036);
    }
  }, [terrain, weather]);

  // Sync live vehicles & obstacles from WebSocket telemetry
  useEffect(() => {
    const e = envRef.current;
    if (!e || !snapshot) return;

    const isAg = terrain === 'agricultural_field' || terrain === 'rough_terrain';
    const activeIds = new Set<string>();
    const allVehicles = [
      ...snapshot.egos.map((v, idx) => ({ v, role: idx === 0 ? 'ego0' : 'ego1' })),
      ...snapshot.traffic_vehicles.map((v) => ({ v, role: 'traffic' }))
    ];

    allVehicles.forEach(({ v, role }, idx) => {
      activeIds.add(v.id);
      const wantTractor = isAg || v.id.toLowerCase().includes('tractor');
      let rig = e.vehicles.get(v.id);

      if (rig && rig.isTractor !== wantTractor) {
        e.scene.remove(rig.group);
        e.vehicles.delete(v.id);
        rig = undefined;
      }

      if (!rig) {
        if (wantTractor) {
          const bodyHex = role === 'ego0' ? 0xc2410c : role === 'ego1' ? 0x16a34a : 0xb91c1c;
          const rimHex = role === 'ego1' ? 0xfacc15 : 0x991b1b;
          rig = buildRealisticTractor(bodyHex, rimHex);
        } else {
          rig = buildRealisticCar(role === 'ego0' ? 0xdc2626 : role === 'ego1' ? 0x2563eb : 0x16a34a);
        }
        e.vehicles.set(v.id, rig);
        e.scene.add(rig.group);
      }

      rig.group.position.set(v.x_m, 0, -v.y_m);
      rig.group.rotation.y = v.heading_rad;

      // Spin wheels proportional to speed
      const spinDelta = v.speed_mps * 0.04;
      for (const w of rig.wheels) {
        w.rotation.z -= spinDelta;
      }

      // Brighten brake taillights when stopped or yielding
      const braking = Math.abs(v.speed_mps) < 0.8 || v.v2v_signal === 'STOP' || v.v2v_signal === 'YIELD';
      for (const bl of rig.brakeLights) {
        (bl.material as THREE.MeshStandardMaterial).emissiveIntensity = braking ? 2.4 : 0.3;
      }

      if (idx === 0) {
        primaryPosRef.current = { x: v.x_m, z: -v.y_m, heading: v.heading_rad };
      }
    });

    for (const [id, rig] of e.vehicles.entries()) {
      if (!activeIds.has(id)) {
        e.scene.remove(rig.group);
        e.vehicles.delete(id);
      }
    }

    const activeObs = new Set<number>();
    for (const obs of snapshot.static_obstacles ?? []) {
      activeObs.add(obs.id);
      if (!e.obstacles.has(obs.id)) {
        const g = buildObstacle(obs.type, obs.length_m, obs.width_m);
        g.position.set(obs.x_m, 0, -obs.y_m);
        g.rotation.y = obs.heading_rad;
        e.obstacles.set(obs.id, g);
        e.scene.add(g);
      }
    }
    for (const [id, g] of e.obstacles.entries()) {
      if (!activeObs.has(id)) {
        e.scene.remove(g);
        e.obstacles.delete(id);
      }
    }
  }, [snapshot, terrain]);

  return (
    <div
      ref={containerRef}
      className="relative h-[470px] w-full overflow-hidden rounded-xl border border-slate-700/80 bg-sky-900 shadow-lg"
    >
      <div className="pointer-events-none absolute left-3 top-3 rounded-md bg-slate-900/75 px-2.5 py-1 text-xs font-medium text-white backdrop-blur">
        Drag to orbit · Scroll to zoom · {terrain.replace('_', ' ')} · {weather}
      </div>
    </div>
  );
};
