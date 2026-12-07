import * as THREE from 'three';

const container = document.getElementById('canvas-container');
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
// Front direction of the plate points toward -Z (away from camera)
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

// Main flat plate (representing the MPU breakout board)
const plateMesh = new THREE.Mesh(new THREE.BoxGeometry(2.6, 0.18, 3.2), pcbMat);
plateGroup.add(plateMesh);

// Front edge indicator bar (-Z side) so forward orientation is clear
const frontBar = new THREE.Mesh(new THREE.BoxGeometry(2.6, 0.22, 0.25), frontBarMat);
frontBar.position.set(0, 0.02, -1.475);
plateGroup.add(frontBar);

// Center IC block (representing the MPU-6500 sensor)
const sensorChip = new THREE.Mesh(new THREE.BoxGeometry(0.75, 0.14, 0.75), chipMat);
sensorChip.position.set(0, 0.16, 0);
plateGroup.add(sensorChip);

scene.add(plateGroup);

// 4. Orientation State (in degrees)
let roll = 0;
let pitch = 0;
let yaw = 0;

function wrapAngle(deg) {
  let angle = ((deg + 180) % 360 + 360) % 360 - 180;
  return angle;
}

function updateHud() {
  rollEl.textContent = `${roll.toFixed(1)}°`;
  pitchEl.textContent = `${pitch.toFixed(1)}°`;
  yawEl.textContent = `${yaw.toFixed(1)}°`;
  rollSlider.value = roll.toFixed(1);
}

function applyOrientation() {
  const degToRad = Math.PI / 180;
  plateGroup.rotation.y = yaw * degToRad;
  plateGroup.rotation.x = pitch * degToRad;
  plateGroup.rotation.z = -roll * degToRad;
}

// 5. Manual Pointer Drag (Mouse & Touchpad)
let isDragging = false;
let lastX = 0;
let lastY = 0;
const sensitivity = 0.35;

container.addEventListener('pointerdown', (event) => {
  isDragging = true;
  lastX = event.clientX;
  lastY = event.clientY;
  container.setPointerCapture(event.pointerId);
});

container.addEventListener('pointermove', (event) => {
  if (!isDragging) return;

  const dx = event.clientX - lastX;
  const dy = event.clientY - lastY;
  lastX = event.clientX;
  lastY = event.clientY;

  if (event.shiftKey) {
    roll = wrapAngle(roll + dx * sensitivity);
  } else {
    yaw = wrapAngle(yaw + dx * sensitivity);
    pitch = wrapAngle(pitch + dy * sensitivity);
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
  roll = parseFloat(rollSlider.value);
  updateHud();
});

resetBtn.addEventListener('click', () => {
  roll = 0;
  pitch = 0;
  yaw = 0;
  updateHud();
});

// 6. Render & Resize Loop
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