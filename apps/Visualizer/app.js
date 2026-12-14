import * as THREE from 'three';

// --- Safe DOM helpers ---
const $ = (id) => document.getElementById(id);

const canvasContainer = $('canvas-container');
const statusEl = $('status');
const connectBtn = $('connectBtn');
const calibrateBtn = $('calibrateBtn');
const wsUrlInput = $('wsUrlInput');
const connectWsBtn = $('connectWsBtn');
const wsStatusEl = $('wsStatus');

const rollValEl = $('roll-val');
const pitchValEl = $('pitch-val');
const yawValEl = $('yaw-val');
const rollSlider = $('roll-slider');
const resetBtn = $('reset-btn');

function setMainStatus(text, type = '') {
  if (!statusEl) return;
  statusEl.textContent = text;
  statusEl.className = `status${type ? ` ${type}` : ''}`;
}

function setWsStatus(text, type = '') {
  if (!wsStatusEl) return;
  wsStatusEl.textContent = text;
  wsStatusEl.className = `status wifi-status${type ? ` ${type}` : ''}`;
}

// --- Three.js Scene Setup ---
const scene = new THREE.Scene();
scene.background = new THREE.Color(0x0f172a);

const width = canvasContainer ? canvasContainer.clientWidth || window.innerWidth : window.innerWidth;
const height = canvasContainer ? canvasContainer.clientHeight || window.innerHeight : window.innerHeight;

const camera = new THREE.PerspectiveCamera(45, width / height, 0.1, 100);
camera.position.set(0, 2.6, 4.8);
camera.lookAt(0, 0, 0);

const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setSize(width, height);
renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));

if (canvasContainer) {
  canvasContainer.innerHTML = '';
  canvasContainer.appendChild(renderer.domElement);
}

// Lighting & Grid
const ambientLight = new THREE.AmbientLight(0xffffff, 0.7);
scene.add(ambientLight);

const dirLight = new THREE.DirectionalLight(0xffffff, 1.1);
dirLight.position.set(4, 6, 5);
scene.add(dirLight);

const gridHelper = new THREE.GridHelper(8, 16, 0x334155, 0x1e293b);
gridHelper.position.y = -1.2;
scene.add(gridHelper);

const axesHelper = new THREE.AxesHelper(1.5);
scene.add(axesHelper);

// --- 3D Hand Model ---
const modelGroup = new THREE.Group();
scene.add(modelGroup);

const palmMat = new THREE.MeshStandardMaterial({
  color: 0x1e293b,
  roughness: 0.42,
  metalness: 0.35,
});
const fingerMat = new THREE.MeshStandardMaterial({
  color: 0x38bdf8,
  roughness: 0.32,
  metalness: 0.25,
});
const jointMat = new THREE.MeshStandardMaterial({
  color: 0x94a3b8,
  roughness: 0.3,
  metalness: 0.5,
});

// Trapezoid palm body (wider at knuckles -Z, narrower at wrist +Z)
const palmShape = new THREE.Shape();
palmShape.moveTo(-0.46, -0.68); // wrist-left (+Z after rotation)
palmShape.lineTo(0.46, -0.68);  // wrist-right
palmShape.lineTo(0.68, 0.56);   // knuckle-right (-Z after rotation)
palmShape.lineTo(-0.68, 0.56);  // knuckle-left
palmShape.closePath();

const palmGeo = new THREE.ExtrudeGeometry(palmShape, {
  depth: 0.16,
  bevelEnabled: true,
  bevelThickness: 0.04,
  bevelSize: 0.04,
  bevelSegments: 3,
});
palmGeo.rotateX(-Math.PI / 2);
palmGeo.translate(0, -0.08, 0.12);

const palm = new THREE.Mesh(palmGeo, palmMat);
modelGroup.add(palm);

// Helper to build a 2-segment finger with a knuckle joint
function addFinger({
  x,
  y = 0,
  z,
  yaw = 0,
  pitch = -0.12,
  proxLen = 0.58,
  distLen = 0.46,
  radius = 0.105,
}) {
  const fingerRoot = new THREE.Group();
  fingerRoot.position.set(x, y, z);
  fingerRoot.rotation.y = yaw;
  fingerRoot.rotation.x = pitch;

  const knuckle = new THREE.Mesh(new THREE.SphereGeometry(radius * 1.08, 16, 16), jointMat);
  fingerRoot.add(knuckle);

  const proxGeo = new THREE.CapsuleGeometry(radius, proxLen - radius * 2, 8, 16);
  proxGeo.rotateX(Math.PI / 2);
  const proxMesh = new THREE.Mesh(proxGeo, fingerMat);
  proxMesh.position.set(0, 0, -proxLen * 0.5);
  fingerRoot.add(proxMesh);

  const midJoint = new THREE.Group();
  midJoint.position.set(0, 0, -proxLen);
  midJoint.rotation.x = -0.18;
  fingerRoot.add(midJoint);

  const pipSphere = new THREE.Mesh(new THREE.SphereGeometry(radius * 0.98, 14, 14), jointMat);
  midJoint.add(pipSphere);

  const distGeo = new THREE.CapsuleGeometry(radius * 0.9, distLen - radius * 1.8, 8, 16);
  distGeo.rotateX(Math.PI / 2);
  const distMesh = new THREE.Mesh(distGeo, fingerMat);
  distMesh.position.set(0, 0, -distLen * 0.5);
  midJoint.add(distMesh);

  modelGroup.add(fingerRoot);
}

// Thumb
addFinger({
  x: -0.72,
  y: -0.02,
  z: 0.35,
  yaw: 0.65,
  pitch: -0.15,
  proxLen: 0.46,
  distLen: 0.36,
  radius: 0.115,
});

// Index finger
addFinger({
  x: -0.46,
  y: 0.01,
  z: -0.48,
  yaw: 0.08,
  pitch: -0.08,
  proxLen: 0.62,
  distLen: 0.48,
  radius: 0.105,
});

// Middle finger
addFinger({
  x: -0.15,
  y: 0.02,
  z: -0.48,
  yaw: 0.01,
  pitch: -0.06,
  proxLen: 0.7,
  distLen: 0.52,
  radius: 0.11,
});

// Ring finger
addFinger({
  x: 0.16,
  y: 0.01,
  z: -0.48,
  yaw: -0.05,
  pitch: -0.1,
  proxLen: 0.64,
  distLen: 0.48,
  radius: 0.105,
});

// Pinky finger
addFinger({
  x: 0.46,
  y: -0.01,
  z: -0.45,
  yaw: -0.14,
  pitch: -0.16,
  proxLen: 0.48,
  distLen: 0.38,
  radius: 0.09,
});

// --- Orientation & Calibration State ---
let rawRoll = 0;
let rawPitch = 0;
let rawYaw = 0;

let offsetRoll = 0;
let offsetPitch = 0;
let offsetYaw = 0;

let manualRoll = 0;
let manualPitch = 0;
let manualYaw = 0;

let serialConnected = false;
let serialPort = null;
let serialReader = null;
let serialKeepReading = false;

let ws = null;
let wsConnected = false;

const degToRad = (deg) => (deg * Math.PI) / 180;

function hasLiveSensor() {
  return serialConnected || wsConnected;
}

function updateReadouts(rollDeg, pitchDeg, yawDeg) {
  if (rollValEl) rollValEl.textContent = `${rollDeg.toFixed(1)}°`;
  if (pitchValEl) pitchValEl.textContent = `${pitchDeg.toFixed(1)}°`;
  if (yawValEl) yawValEl.textContent = `${yawDeg.toFixed(1)}°`;
}

function applyOrientation() {
  let displayRoll;
  let displayPitch;
  let displayYaw;

  if (hasLiveSensor()) {
    displayRoll = rawRoll - offsetRoll + manualRoll;
    displayPitch = rawPitch - offsetPitch + manualPitch;
    displayYaw = rawYaw - offsetYaw + manualYaw;
  } else {
    displayRoll = manualRoll;
    displayPitch = manualPitch;
    displayYaw = manualYaw;
  }

  modelGroup.rotation.order = 'YXZ';
  modelGroup.rotation.y = degToRad(displayYaw);
  modelGroup.rotation.x = degToRad(displayRoll);
  modelGroup.rotation.z = degToRad(-displayPitch);

  updateReadouts(displayRoll, displayPitch, displayYaw);
}

function parseIncomingSample(line) {
  const trimmed = line.trim();
  if (!trimmed) return false;

  // Support JSON {"roll":..., "pitch":..., "yaw":...}
  if (trimmed.startsWith('{')) {
    try {
      const data = JSON.parse(trimmed);
      let updated = false;
      if (typeof data.roll === 'number' && Number.isFinite(data.roll)) {
        rawRoll = data.roll;
        updated = true;
      }
      if (typeof data.pitch === 'number' && Number.isFinite(data.pitch)) {
        rawPitch = data.pitch;
        updated = true;
      }
      if (typeof data.yaw === 'number' && Number.isFinite(data.yaw)) {
        rawYaw = data.yaw;
        updated = true;
      }
      if (!updated) return false;
      applyOrientation();
      return true;
    } catch {
      return false;
    }
  }

  // Support CSV, whitespace-separated, or labeled numbers (e.g. "1.2,-0.5,10.0" or "R:1.2 P:-0.5 Y:10.0")
  const matches = trimmed.match(/[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?/g);
  if (matches && matches.length >= 2) {
    const nums = matches.slice(0, 3).map(Number);
    if (nums.every(Number.isFinite)) {
      rawRoll = nums[0];
      rawPitch = nums[1];
      rawYaw = nums[2] ?? 0;
      applyOrientation();
      return true;
    }
  }
  return false;
}

// --- Web Serial Handling ---
async function disconnectSerial() {
  serialKeepReading = false;
  try {
    if (serialReader) {
      await serialReader.cancel();
      serialReader.releaseLock();
      serialReader = null;
    }
  } catch {
    // Ignore close errors
  }

  try {
    if (serialPort) {
      await serialPort.close();
      serialPort = null;
    }
  } catch {
    // Ignore close errors
  }

  serialConnected = false;
  if (connectBtn) connectBtn.textContent = 'Connect Serial';
  setMainStatus(
    wsConnected ? 'Connected via Wi-Fi WebSocket' : 'Disconnected (manual drag active)',
    wsConnected ? 'connected' : ''
  );
}

async function readSerialLoop() {
  const decoder = new TextDecoder();
  let buffer = '';

  while (serialPort && serialPort.readable && serialKeepReading) {
    serialReader = serialPort.readable.getReader();
    try {
      while (serialKeepReading) {
        const { value, done } = await serialReader.read();
        if (done) break;
        if (value) {
          buffer += decoder.decode(value, { stream: true });
          const lines = buffer.split(/\r?\n/);
          buffer = lines.pop() ?? '';
          for (const line of lines) {
            parseIncomingSample(line);
          }
        }
      }
    } catch (err) {
      if (serialKeepReading) {
        setMainStatus(`Serial read error: ${err.message}`, 'error');
      }
    } finally {
      try {
        serialReader.releaseLock();
      } catch {
        // Ignore unlock errors
      }
      serialReader = null;
    }
  }
}

connectBtn?.addEventListener('click', async () => {
  if (serialConnected) {
    await disconnectSerial();
    return;
  }

  if (!('serial' in navigator)) {
    setMainStatus('Web Serial not supported in this browser', 'error');
    return;
  }

  try {
    serialPort = await navigator.serial.requestPort();
    await serialPort.open({ baudRate: 115200 });
    serialConnected = true;
    serialKeepReading = true;
    connectBtn.textContent = 'Disconnect Serial';
    setMainStatus('Connected via USB Serial', 'connected');
    readSerialLoop();
  } catch (err) {
    serialConnected = false;
    setMainStatus(`Serial connection cancelled/failed: ${err.message}`, 'error');
  }
});

// --- WebSocket Handling ---
function disconnectWebSocket() {
  wsConnected = false;
  const currentWs = ws;
  ws = null;

  if (currentWs) {
    currentWs.onopen = null;
    currentWs.onmessage = null;
    currentWs.onerror = null;
    currentWs.onclose = null;

    if (
      currentWs.readyState === WebSocket.OPEN ||
      currentWs.readyState === WebSocket.CONNECTING
    ) {
      try {
        currentWs.close(1000, 'Client disconnected');
      } catch {
        // Ignore close errors
      }
    }
  }

  if (connectWsBtn) {
    connectWsBtn.disabled = false;
    connectWsBtn.textContent = 'Connect Wi-Fi';
  }
  setWsStatus('Disconnected');
  if (!serialConnected) {
    setMainStatus('Disconnected (manual drag active)');
  }
}

connectWsBtn?.addEventListener('click', () => {
  if (
    ws &&
    (ws.readyState === WebSocket.OPEN || ws.readyState === WebSocket.CONNECTING)
  ) {
    connectWsBtn.disabled = true;
    disconnectWebSocket();
    return;
  }

  const url = (wsUrlInput?.value || 'ws://192.168.4.1/ws').trim();
  if (!url) {
    setWsStatus('Enter a valid WebSocket URL', 'error');
    return;
  }

  setWsStatus(`Connecting to ${url}...`, 'connecting');
  connectWsBtn.disabled = false;
  connectWsBtn.textContent = 'Disconnect';

  try {
    const socketUrl = new URL(url);
    if (socketUrl.protocol !== 'ws:' && socketUrl.protocol !== 'wss:') {
      throw new Error('URL must use ws:// or wss://');
    }
    if (window.location.protocol === 'https:' && socketUrl.protocol === 'ws:') {
      throw new Error('HTTPS pages cannot connect to this ESP32 ws:// server; open the visualizer over HTTP');
    }

    const socket = new WebSocket(socketUrl.href);
    socket.binaryType = 'arraybuffer';
    let connectionErrored = false;
    let sampleCount = 0;
    ws = socket;

    socket.onopen = () => {
      if (ws !== socket) return;
      wsConnected = true;
      connectWsBtn.disabled = false;
      connectWsBtn.textContent = 'Disconnect';
      setWsStatus('Connected; waiting for sensor data...', 'connected');
      setMainStatus('Connected via Wi-Fi WebSocket', 'connected');
    };

    socket.onmessage = (event) => {
      if (ws !== socket) return;
      let payload;
      if (typeof event.data === 'string') {
        payload = event.data;
      } else if (event.data instanceof ArrayBuffer) {
        payload = new TextDecoder().decode(event.data);
      } else {
        setWsStatus('Connected, but received an unsupported data frame', 'error');
        return;
      }

      if (parseIncomingSample(payload)) {
        sampleCount += 1;
        setWsStatus(`Receiving sensor data (${sampleCount} samples)`, 'connected');
      } else {
        const preview = payload.trim().slice(0, 40);
        setWsStatus(
          `Received data, but could not parse it${preview ? `: ${preview}` : ''}`,
          'error'
        );
      }
    };

    socket.onerror = () => {
      if (ws !== socket) return;
      connectionErrored = true;
      setWsStatus('Network error: verify the ESP32 Wi-Fi and WebSocket URL', 'error');
    };

    socket.onclose = () => {
      if (ws !== socket) return;
      const wasConnected = wsConnected;
      wsConnected = false;
      ws = null;
      connectWsBtn.disabled = false;
      connectWsBtn.textContent = 'Connect Wi-Fi';
      setWsStatus(
        wasConnected ? 'Disconnected' : connectionErrored ? 'Connection failed; check ESP32 Wi-Fi and URL' : 'Connection closed before connecting',
        wasConnected ? '' : 'error'
      );
      if (!serialConnected) {
        setMainStatus('Disconnected (manual drag active)');
      }
    };
  } catch (err) {
    ws = null;
    wsConnected = false;
    setWsStatus(`WebSocket setup failed: ${err.message}`, 'error');
    connectWsBtn.disabled = false;
    connectWsBtn.textContent = 'Connect Wi-Fi';
  }
});

// --- Calibrate & Reset Controls ---
calibrateBtn?.addEventListener('click', () => {
  offsetRoll = rawRoll;
  offsetPitch = rawPitch;
  offsetYaw = rawYaw;
  manualRoll = 0;
  manualPitch = 0;
  manualYaw = 0;
  if (rollSlider) rollSlider.value = '0';
  applyOrientation();
  setMainStatus(
    hasLiveSensor()
      ? 'Calibrated zero offset on live stream'
      : 'Zeroed orientation (no live sensor stream active)',
    hasLiveSensor() ? 'connected' : ''
  );
});

rollSlider?.addEventListener('input', (e) => {
  manualRoll = Number(e.target.value) || 0;
  applyOrientation();
});

resetBtn?.addEventListener('click', () => {
  offsetRoll = rawRoll;
  offsetPitch = rawPitch;
  offsetYaw = rawYaw;
  manualRoll = 0;
  manualPitch = 0;
  manualYaw = 0;
  if (rollSlider) rollSlider.value = '0';
  applyOrientation();
});

// --- Pointer Drag Control When Disconnected ---
let isDragging = false;
let prevX = 0;
let prevY = 0;

renderer.domElement.addEventListener('pointerdown', (e) => {
  if (hasLiveSensor()) return;
  isDragging = true;
  prevX = e.clientX;
  prevY = e.clientY;
  renderer.domElement.setPointerCapture(e.pointerId);
});

renderer.domElement.addEventListener('pointermove', (e) => {
  if (!isDragging || hasLiveSensor()) return;
  const dx = e.clientX - prevX;
  const dy = e.clientY - prevY;
  prevX = e.clientX;
  prevY = e.clientY;

  if (e.shiftKey) {
    manualRoll += dx * 0.5;
    if (rollSlider) {
      rollSlider.value = String(Math.max(-180, Math.min(180, manualRoll)));
    }
  } else {
    manualYaw += dx * 0.5;
    manualPitch += dy * 0.5;
  }
  applyOrientation();
});

renderer.domElement.addEventListener('pointerup', (e) => {
  isDragging = false;
  if (renderer.domElement.hasPointerCapture(e.pointerId)) {
    renderer.domElement.releasePointerCapture(e.pointerId);
  }
});

// --- Resize & Animation Loop ---
window.addEventListener('resize', () => {
  const w = canvasContainer ? canvasContainer.clientWidth || window.innerWidth : window.innerWidth;
  const h = canvasContainer ? canvasContainer.clientHeight || window.innerHeight : window.innerHeight;
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
  renderer.setSize(w, h);
});

applyOrientation();

function animate() {
  requestAnimationFrame(animate);
  renderer.render(scene, camera);
}
animate();