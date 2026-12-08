import * as THREE from 'three';

const container = document.getElementById('canvas-container');
const statusEl = document.getElementById('status');
const connectBtn = document.getElementById('connect-btn');
const zeroBtn = document.getElementById('zero-btn');
const calibrateBtn = document.getElementById('calibrate-btn');
const rollEl = document.getElementById('roll-val');
const pitchEl = document.getElementById('pitch-val');
const yawEl = document.getElementById('yaw-val');
const rollSlider = document.getElementById('roll-slider');
const resetBtn = document.getElementById('reset-btn');

// 1. Scene, Camera, and Renderer
const scene = new THREE.Scene();
scene.background = new THREE.Color(0x0f172a);

const camera = new THREE.PerspectiveCamera(
  45,
  window.innerWidth / window.innerHeight,
  0.1,
  100
);
camera.position.set(0, 4.2, 6.8);
camera.lookAt(0, 0, 0);

const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setSize(window.innerWidth, window.innerHeight);
renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
container.appendChild(renderer.domElement);

// 2. Lighting and Reference Grid
const grid = new THREE.GridHelper(10, 10, 0x334155, 0x1e293b);
grid.position.y = -1.8;
scene.add(grid);

const ambientLight = new THREE.AmbientLight(0xffffff, 0.75);
scene.add(ambientLight);

const keyLight = new THREE.DirectionalLight(0xffffff, 1.25);
keyLight.position.set(4, 9, 6);
scene.add(keyLight);

// 3. Build Single MPU Plate Object
const plateGroup = new THREE.Group();
plateGroup.rotation.order = 'YXZ';

const pcbMat = new THREE.MeshStandardMaterial({
  color: 0x1e3a8a,
  roughness: 0.45,
  metalness: 0.15,
});

const frontBarMat = new THREE.MeshStandardMaterial({
  color: 0x38bdf8,
  roughness: 0.3,
});

const chipMat = new THREE.MeshStandardMaterial({
  color: 0x334155,
  roughness: 0.5,
  metalness: 0.3,
});

const plateMesh = new THREE.Mesh(new THREE.BoxGeometry(2.6, 0.18, 3.2), pcbMat);
plateGroup.add(plateMesh);

const frontBar = new THREE.Mesh(new THREE.BoxGeometry(2.6, 0.22, 0.25), frontBarMat);
frontBar.position.set(0, 0.02, -1.475);
plateGroup.add(frontBar);

const sensorChip = new THREE.Mesh(new THREE.BoxGeometry(0.75, 0.14, 0.75), chipMat);
sensorChip.position.set(0, 0.16, 0);
plateGroup.add(sensorChip);

scene.add(plateGroup);

// 4. Orientation & Drift Calibration State (in degrees)
let rawRoll = 0;
let rawPitch = 0;
let rawYaw = 0;

let offsetRoll = 0;
let offsetPitch = 0;
let offsetYaw = 0;

let displayRoll = 0;
let displayPitch = 0;
let displayYaw = 0;

let rawTimeSec = null;
let driftRateRoll = 0;
let driftRatePitch = 0;
let driftRateYaw = 0;
let driftAnchorTimeSec = 0;

let isCalibrating = false;
let calSamples = [];
const CAL_DURATION_SEC = 1.5;

let serialConnected = false;

function wrapAngle(deg) {
  return (((deg + 180) % 360) + 360) % 360 - 180;
}

function setStatus(text, type = '') {
  statusEl.textContent = text;
  statusEl.className = `status ${type}`.trim();
}

function updateHud() {
  rollEl.textContent = `${displayRoll.toFixed(1)}°`;
  pitchEl.textContent = `${displayPitch.toFixed(1)}°`;
  yawEl.textContent = `${displayYaw.toFixed(1)}°`;
  rollSlider.value = displayRoll.toFixed(1);
}

function applyOrientation() {
  const degToRad = Math.PI / 180;
  plateGroup.rotation.y = displayYaw * degToRad;
  plateGroup.rotation.x = displayRoll * degToRad;
  plateGroup.rotation.z = -displayPitch * degToRad;
}

function updateDisplayFromSerial() {
  const elapsedSec = rawTimeSec === null ? 0 : Math.max(0, rawTimeSec - driftAnchorTimeSec);
  const driftedRoll = rawRoll - driftRateRoll * elapsedSec;
  const driftedPitch = rawPitch - driftRatePitch * elapsedSec;
  const driftedYaw = rawYaw - driftRateYaw * elapsedSec;

  displayRoll = wrapAngle(driftedRoll - offsetRoll);
  displayPitch = wrapAngle(driftedPitch - offsetPitch);
  displayYaw = wrapAngle(driftedYaw - offsetYaw);
  updateHud();
}

function finishDriftCalibration() {
  isCalibrating = false;
  calibrateBtn.disabled = false;
  calibrateBtn.textContent = 'Calibrate';

  if (calSamples.length >= 4) {
    const mid = Math.floor(calSamples.length / 2);
    const firstHalf = calSamples.slice(0, mid);
    const secondHalf = calSamples.slice(mid);

    const avgT1 = firstHalf.reduce((s, x) => s + x.t, 0) / firstHalf.length;
    const avgT2 = secondHalf.reduce((s, x) => s + x.t, 0) / secondHalf.length;
    const dt = avgT2 - avgT1;

    const avgY1 = firstHalf.reduce((s, x) => s + x.y, 0) / firstHalf.length;
    const avgY2 = secondHalf.reduce((s, x) => s + x.y, 0) / secondHalf.length;

    const avgR1 = firstHalf.reduce((s, x) => s + x.r, 0) / firstHalf.length;
    const avgR2 = secondHalf.reduce((s, x) => s + x.r, 0) / secondHalf.length;

    const avgP1 = firstHalf.reduce((s, x) => s + x.p, 0) / firstHalf.length;
    const avgP2 = secondHalf.reduce((s, x) => s + x.p, 0) / secondHalf.length;

    if (dt > 0.2) {
      driftRateRoll = (avgR2 - avgR1) / dt;
      driftRatePitch = (avgP2 - avgP1) / dt;
      driftRateYaw = (avgY2 - avgY1) / dt;
    }

    const last = calSamples[calSamples.length - 1];
    driftAnchorTimeSec = last.t;
    offsetRoll = last.r;
    offsetPitch = last.p;
    offsetYaw = last.y;
    updateDisplayFromSerial();
    setStatus('Calibrated — drift compensated & zeroed', 'connected');
  } else {
    setStatus('Connected — live IMU streaming', 'connected');
  }

  calSamples = [];
}

// 5. Web Serial Connection
let activePort = null;
let activeReader = null;
let readLoopPromise = null;

async function disconnectSerial() {
  serialConnected = false;
  isCalibrating = false;
  calSamples = [];
  calibrateBtn.disabled = false;
  calibrateBtn.textContent = 'Calibrate';

  if (activeReader) {
    try {
      await activeReader.cancel();
    } catch (_) {}
    activeReader = null;
  }
  if (readLoopPromise) {
    try {
      await readLoopPromise;
    } catch (_) {}
    readLoopPromise = null;
  }
  if (activePort) {
    try {
      await activePort.close();
    } catch (_) {}
    activePort = null;
  }
  connectBtn.textContent = 'Connect Serial';
  setStatus('Disconnected (manual drag active)');
}

async function readSerialLoop(port) {
  const textDecoder = new TextDecoderStream();
  const pipeDone = port.readable.pipeTo(textDecoder.writable).catch(() => {});
  const reader = textDecoder.readable.getReader();
  activeReader = reader;

  let buffer = '';
  try {
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      buffer += value;

      const lines = buffer.split('\n');
      buffer = lines.pop();

      for (const line of lines) {
        const trimmed = line.trim();
        if (!trimmed.startsWith('RPY:')) continue;

        const parts = trimmed.slice(4).split(',');
        if (parts.length !== 3) continue;

        const r = parseFloat(parts[0]);
        const p = parseFloat(parts[1]);
        const y = parseFloat(parts[2]);

        if (!Number.isNaN(r) && !Number.isNaN(p) && !Number.isNaN(y)) {
          const nowSec = performance.now() / 1000;
          rawTimeSec = nowSec;
          rawRoll = r;
          rawPitch = p;
          rawYaw = y;

          if (isCalibrating) {
            calSamples.push({ t: nowSec, r, p, y });
            if (nowSec - calSamples[0].t >= CAL_DURATION_SEC) {
              finishDriftCalibration();
            }
          } else {
            updateDisplayFromSerial();
          }
        }
      }
    }
  } catch (err) {
    if (serialConnected) {
      setStatus(`Serial error: ${err.message}`, 'error');
    }
  } finally {
    reader.releaseLock();
    await pipeDone;
    if (serialConnected) {
      await disconnectSerial();
    }
  }
}

connectBtn.addEventListener('click', async () => {
  if (serialConnected) {
    await disconnectSerial();
    return;
  }

  if (!('serial' in navigator)) {
    setStatus('Web Serial unsupported here. Use Chrome or Edge.', 'error');
    return;
  }

  try {
    const port = await navigator.serial.requestPort();
    await port.open({ baudRate: 115200 });
    activePort = port;
    serialConnected = true;
    rawTimeSec = null;
    driftRateRoll = 0;
    driftRatePitch = 0;
    driftRateYaw = 0;
    driftAnchorTimeSec = 0;
    connectBtn.textContent = 'Disconnect';
    setStatus('Connected — live IMU streaming', 'connected');
    readLoopPromise = readSerialLoop(port);
  } catch (err) {
    setStatus(`Connection failed: ${err.message}`, 'error');
  }
});

zeroBtn.addEventListener('click', () => {
  const nowSec = rawTimeSec ?? performance.now() / 1000;
  const elapsedSec = Math.max(0, nowSec - driftAnchorTimeSec);
  offsetRoll = rawRoll - driftRateRoll * elapsedSec;
  offsetPitch = rawPitch - driftRatePitch * elapsedSec;
  offsetYaw = rawYaw - driftRateYaw * elapsedSec;
  updateDisplayFromSerial();
});

calibrateBtn.addEventListener('click', () => {
  if (!serialConnected || isCalibrating) return;
  isCalibrating = true;
  calSamples = [];
  calibrateBtn.disabled = true;
  calibrateBtn.textContent = 'Calibrating...';
  setStatus('Hold sensor still for 1.5s...', 'connected');
});

// 6. Manual Pointer Drag (when disconnected)
let isDragging = false;
let lastX = 0;
let lastY = 0;
const sensitivity = 0.35;

container.addEventListener('pointerdown', (event) => {
  if (serialConnected) return;
  isDragging = true;
  lastX = event.clientX;
  lastY = event.clientY;
  container.setPointerCapture(event.pointerId);
});

container.addEventListener('pointermove', (event) => {
  if (!isDragging || serialConnected) return;

  const dx = event.clientX - lastX;
  const dy = event.clientY - lastY;
  lastX = event.clientX;
  lastY = event.clientY;

  if (event.shiftKey) {
    displayRoll = wrapAngle(displayRoll + dx * sensitivity);
  } else {
    displayYaw = wrapAngle(displayYaw + dx * sensitivity);
    displayPitch = wrapAngle(displayPitch + dy * sensitivity);
  }

  updateHud();
});

function stopDragging(event) {
  if (!isDragging) return;
  isDragging = false;
  if (event && container.hasPointerCapture(event.pointerId)) {
    container.releasePointerCapture(event.pointerId);
  }
}

container.addEventListener('pointerup', stopDragging);
container.addEventListener('pointercancel', stopDragging);

rollSlider.addEventListener('input', () => {
  if (serialConnected) return;
  displayRoll = parseFloat(rollSlider.value);
  updateHud();
});

resetBtn.addEventListener('click', () => {
  if (serialConnected) {
    const nowSec = rawTimeSec ?? performance.now() / 1000;
    const elapsedSec = Math.max(0, nowSec - driftAnchorTimeSec);
    offsetRoll = rawRoll - driftRateRoll * elapsedSec;
    offsetPitch = rawPitch - driftRatePitch * elapsedSec;
    offsetYaw = rawYaw - driftRateYaw * elapsedSec;
    updateDisplayFromSerial();
  } else {
    displayRoll = 0;
    displayPitch = 0;
    displayYaw = 0;
    updateHud();
  }
});

// 7. Render & Resize Loop
function animate() {
  requestAnimationFrame(animate);
  applyOrientation();
  renderer.render(scene, camera);
}
animate();

window.addEventListener('resize', () => {
  camera.aspect = window.innerWidth / window.innerHeight;
  camera.updateProjectionMatrix();
  renderer.setSize(window.innerWidth, window.innerHeight);
});