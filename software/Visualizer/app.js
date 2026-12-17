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
const rollEnabledEl = $('roll-enabled');
const pitchEnabledEl = $('pitch-enabled');
const yawEnabledEl = $('yaw-enabled');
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

const rollAxis = new THREE.Vector3(1, 0, 0);
const pitchAxis = new THREE.Vector3(0, 0, -1);
const yawAxis = new THREE.Vector3(0, 1, 0);
const rollQuaternion = new THREE.Quaternion();
const pitchQuaternion = new THREE.Quaternion();
const yawQuaternion = new THREE.Quaternion();
const modelQuaternion = new THREE.Quaternion();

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

const fingerRig = {};
const fingerTargets = { index: 0, middle: 0, pinky: 0 };
const fingerNames = Object.keys(fingerTargets);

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
  name,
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
  fingerRig[name] = {
    root: fingerRoot,
    midJoint,
    x,
    z,
    proxLen,
    distLen,
    baseRootRotationY: fingerRoot.rotation.y,
    baseMidRotationY: midJoint.rotation.y,
  };
}

// Thumb
addFinger({
  name: 'thumb',
  x: -0.62,
  y: -0.02,
  z: -0.12,
  yaw: 0.65,
  pitch: -0.15,
  proxLen: 0.46,
  distLen: 0.36,
  radius: 0.115,
});

// Index finger
addFinger({
  name: 'index',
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
  name: 'middle',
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
  name: 'ring',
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
  name: 'pinky',
  x: 0.46,
  y: -0.01,
  z: -0.45,
  yaw: -0.14,
  pitch: -0.16,
  proxLen: 0.48,
  distLen: 0.38,
  radius: 0.09,
});

for (const name of Object.keys(fingerTargets)) {
  if (!fingerRig[name]) {
    console.warn(`Finger rig node "${name}" was not found; bend input will be ignored.`);
  }
}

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

let modelRoll = 0;
let modelPitch = 0;
let modelYaw = 0;
let calibrationCountdownTimer = null;
let calibrationCountdown = 0;

let serialConnected = false;
let serialPort = null;
let serialReader = null;
let serialKeepReading = false;

let ws = null;
let wsConnected = false;

const readoutEnabled = {
  roll: rollEnabledEl?.checked ?? true,
  pitch: pitchEnabledEl?.checked ?? true,
  yaw: yawEnabledEl?.checked ?? true,
};

const degToRad = (deg) => (deg * Math.PI) / 180;

function updateFingerStates(flags) {
  for (let i = 0; i < 3; i++) {
    fingerTargets[fingerNames[i]] = flags[i] === '1' ? 1 : 0;
  }
}

function parseFingerFlags(value) {
  if (typeof value === 'string' && /^[01]{3}$/.test(value)) {
    updateFingerStates(value);
    return true;
  }
  if (
    Array.isArray(value) &&
    value.length === 3 &&
    value.every((flag) => flag === 0 || flag === 1 || typeof flag === 'boolean')
  ) {
    updateFingerStates(value.map((flag) => (flag === 1 || flag === true ? '1' : '0')).join(''));
    return true;
  }
  return false;
}

function solveFingerPose(rig, target) {
  const dx = target.x - rig.x;
  const dz = target.z - rig.z;
  const maxReach = rig.proxLen + rig.distLen;
  const minReach = Math.abs(rig.proxLen - rig.distLen);
  const distance = THREE.MathUtils.clamp(
    Math.hypot(dx, dz),
    minReach + 1e-4,
    maxReach - 1e-4
  );
  const cosJoint = THREE.MathUtils.clamp(
    (distance * distance - rig.proxLen * rig.proxLen - rig.distLen * rig.distLen) /
      (2 * rig.proxLen * rig.distLen),
    -1,
    1
  );
  const jointAngle = Math.acos(cosJoint);
  const baseToTargetAngle = Math.atan2(-dx, -dz);
  const jointOffset = Math.atan2(
    rig.distLen * Math.sin(jointAngle),
    rig.proxLen + rig.distLen * Math.cos(jointAngle)
  );

  return {
    rootYaw: baseToTargetAngle - jointOffset,
    midYaw: jointAngle,
  };
}

function getPinchPoint(fingerRigNode, thumbRigNode) {
  return {
    x: (fingerRigNode.x + thumbRigNode.x) / 2,
    z: (fingerRigNode.z + thumbRigNode.z) / 2 - 0.45,
  };
}

function hasLiveSensor() {
  return serialConnected || wsConnected;
}

function updateReadouts(modelRollDeg, modelPitchDeg, modelYawDeg) {
  const rollReadoutDeg = modelPitchDeg;
  const pitchReadoutDeg = modelRollDeg;
  if (rollValEl) rollValEl.textContent = `${rollReadoutDeg.toFixed(1)}°`;
  if (pitchValEl) pitchValEl.textContent = `${pitchReadoutDeg.toFixed(1)}°`;
  if (yawValEl) yawValEl.textContent = `${modelYawDeg.toFixed(1)}°`;
}

function applyOrientation() {
  let nextRoll;
  let nextPitch;
  let nextYaw;

  if (hasLiveSensor()) {
    nextRoll = rawRoll - offsetRoll + manualRoll;
    nextPitch = rawPitch - offsetPitch + manualPitch;
    nextYaw = rawYaw - offsetYaw + manualYaw;
  } else {
    nextRoll = manualRoll;
    nextPitch = manualPitch;
    nextYaw = manualYaw;
  }

  if (readoutEnabled.pitch) modelRoll = nextRoll;
  if (readoutEnabled.roll) modelPitch = nextPitch;
  if (readoutEnabled.yaw) modelYaw = nextYaw;

  rollQuaternion.setFromAxisAngle(rollAxis, degToRad(modelRoll));
  pitchQuaternion.setFromAxisAngle(pitchAxis, degToRad(modelPitch));
  yawQuaternion.setFromAxisAngle(yawAxis, degToRad(modelYaw));
  modelQuaternion.copy(yawQuaternion).multiply(rollQuaternion).multiply(pitchQuaternion);
  modelGroup.quaternion.copy(modelQuaternion);

  updateReadouts(modelRoll, modelPitch, modelYaw);
}

function clearCalibrationCountdown() {
  if (calibrationCountdownTimer !== null) {
    window.clearInterval(calibrationCountdownTimer);
    calibrationCountdownTimer = null;
  }
}

function finishCalibration() {
  clearCalibrationCountdown();
  calibrationCountdown = 0;
  offsetRoll = rawRoll;
  offsetPitch = rawPitch;
  offsetYaw = rawYaw;
  manualRoll = 0;
  manualPitch = 0;
  manualYaw = 0;
  if (rollSlider) rollSlider.value = '0';
  if (calibrateBtn) {
    calibrateBtn.disabled = false;
    calibrateBtn.textContent = 'Calibrated';
  }
  applyOrientation();
  setMainStatus('Calibration complete; neutral hand pose set', 'connected');
}

function cancelCalibration() {
  if (calibrationCountdownTimer === null) return;
  clearCalibrationCountdown();
  calibrationCountdown = 0;
  if (calibrateBtn) {
    calibrateBtn.disabled = false;
    calibrateBtn.textContent = 'Calibrate';
  }
}

function parseIncomingSample(line) {
  const trimmed = line.trim();
  if (!trimmed) return false;

  // Support JSON {"roll":..., "pitch":..., "yaw":...}
  if (trimmed.startsWith('{')) {
    try {
      const data = JSON.parse(trimmed);
      let orientationUpdated = false;
      let fingerUpdated = false;
      if (typeof data.roll === 'number' && Number.isFinite(data.roll)) {
        rawRoll = data.roll;
        orientationUpdated = true;
      }
      if (typeof data.pitch === 'number' && Number.isFinite(data.pitch)) {
        rawPitch = data.pitch;
        orientationUpdated = true;
      }
      if (typeof data.yaw === 'number' && Number.isFinite(data.yaw)) {
        rawYaw = data.yaw;
        orientationUpdated = true;
      }
      if (data.fingers !== undefined) {
        fingerUpdated = parseFingerFlags(data.fingers);
      }
      if (!orientationUpdated && !fingerUpdated) return false;
      if (orientationUpdated) applyOrientation();
      return true;
    } catch {
      return false;
    }
  }

  const fingerMatch = trimmed.match(/(?:^|[,;\s])F:\s*([01]{3})(?=$|[,;\s])/i);
  const fingerUpdated = fingerMatch ? parseFingerFlags(fingerMatch[1]) : false;
  const orientationText = trimmed.replace(/(?:^|[,;\s])F:\s*[01]{3}(?=$|[,;\s])/i, ' ');

  // Support CSV, whitespace-separated, or labeled numbers (e.g. "1.2,-0.5,10.0" or "R:1.2 P:-0.5 Y:10.0")
  const matches = orientationText.match(/[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?/g);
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
  return fingerUpdated;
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
  if (!wsConnected) cancelCalibration();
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
            const message = line.trim();
            if (message === 'CAL_DONE') {
              finishCalibration();
            } else {
              parseIncomingSample(message);
            }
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

async function sendSerialCommand(command) {
  if (!serialPort?.writable) {
    throw new Error('USB Serial is not writable');
  }

  const writer = serialPort.writable.getWriter();
  try {
    await writer.write(new TextEncoder().encode(`${command}\n`));
  } finally {
    writer.releaseLock();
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
  cancelCalibration();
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

      let samplesReceived = 0;
      let calibrationCompleted = false;
      for (const line of payload.split(/\r?\n/)) {
        const message = line.trim();
        if (message === 'CAL_DONE') {
          finishCalibration();
          calibrationCompleted = true;
        } else if (parseIncomingSample(message)) {
          samplesReceived += 1;
        }
      }

      if (samplesReceived > 0) {
        sampleCount += samplesReceived;
        setWsStatus(`Receiving sensor data (${sampleCount} samples)`, 'connected');
      } else if (!calibrationCompleted) {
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
      cancelCalibration();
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
calibrateBtn?.addEventListener('click', async () => {
  const websocketAvailable = ws?.readyState === WebSocket.OPEN;
  const serialAvailable = serialConnected && Boolean(serialPort?.writable);
  if (!websocketAvailable && !serialAvailable) {
    setMainStatus('Connect to the ESP32 via Wi-Fi or USB Serial before calibrating', 'error');
    return;
  }
  if (calibrationCountdownTimer !== null) return;

  try {
    if (websocketAvailable) {
      ws.send('CALIBRATE');
    } else {
      await sendSerialCommand('CALIBRATE');
    }
  } catch (err) {
    setMainStatus(`Could not start calibration: ${err.message}`, 'error');
    return;
  }

  calibrationCountdown = 8;
  if (calibrateBtn) {
    calibrateBtn.disabled = true;
    calibrateBtn.textContent = `Calibrating (${calibrationCountdown}s)`;
  }
  const updateCalibrationPrompt = () => {
    if (calibrationCountdown > 0) {
      setMainStatus(
        `Hold your hand straight and still; calibrating (${calibrationCountdown}s remaining)`,
        'connecting'
      );
      if (calibrateBtn) {
        calibrateBtn.textContent = `Calibrating (${calibrationCountdown}s)`;
      }
      calibrationCountdown -= 1;
    } else {
      setMainStatus('Keep your hand straight and still; waiting for calibration to finish', 'connecting');
      if (calibrateBtn) calibrateBtn.textContent = 'Finishing calibration...';
    }
  };
  updateCalibrationPrompt();
  calibrationCountdownTimer = window.setInterval(updateCalibrationPrompt, 1000);
});

rollEnabledEl?.addEventListener('change', () => {
  readoutEnabled.roll = rollEnabledEl.checked;
  applyOrientation();
});

pitchEnabledEl?.addEventListener('change', () => {
  readoutEnabled.pitch = pitchEnabledEl.checked;
  applyOrientation();
});

yawEnabledEl?.addEventListener('change', () => {
  readoutEnabled.yaw = yawEnabledEl.checked;
  applyOrientation();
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

const animationTimer = new THREE.Timer();
animationTimer.connect(document);

function animate() {
  requestAnimationFrame(animate);
  animationTimer.update();
  const smoothing = 1 - Math.exp(-12 * animationTimer.getDelta());

  const thumbRig = fingerRig.thumb;
  const activePinchPoints = [];
  for (const [name, target] of Object.entries(fingerTargets)) {
    const rig = fingerRig[name];
    if (!rig) continue;

    let pose = {
      rootYaw: rig.baseRootRotationY,
      midYaw: rig.baseMidRotationY,
    };
    if (target) {
      const pinchPoint = getPinchPoint(rig, thumbRig);
      pose = solveFingerPose(rig, pinchPoint);
      activePinchPoints.push(pinchPoint);
    }

    rig.root.rotation.y = THREE.MathUtils.lerp(rig.root.rotation.y, pose.rootYaw, smoothing);
    rig.midJoint.rotation.y = THREE.MathUtils.lerp(rig.midJoint.rotation.y, pose.midYaw, smoothing);
  }

  if (thumbRig) {
    let thumbPose = {
      rootYaw: thumbRig.baseRootRotationY,
      midYaw: thumbRig.baseMidRotationY,
    };
    if (activePinchPoints.length) {
      const target = activePinchPoints.reduce(
        (sum, point) => ({ x: sum.x + point.x, z: sum.z + point.z }),
        { x: 0, z: 0 }
      );
      target.x /= activePinchPoints.length;
      target.z /= activePinchPoints.length;
      thumbPose = solveFingerPose(thumbRig, target);
    }
    thumbRig.root.rotation.y = THREE.MathUtils.lerp(
      thumbRig.root.rotation.y,
      thumbPose.rootYaw,
      smoothing
    );
    thumbRig.midJoint.rotation.y = THREE.MathUtils.lerp(
      thumbRig.midJoint.rotation.y,
      thumbPose.midYaw,
      smoothing
    );
  }

  renderer.render(scene, camera);
}
animate();