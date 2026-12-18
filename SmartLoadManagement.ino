/*
  Smart Load Management System - Phase 2
  ESP32 + optional INA219 per-load measurement (DC loads)

  Libraries (Arduino Library Manager):
    - Adafruit INA219   (also installs Adafruit BusIO)
  Built in: WiFi, WebServer, Preferences, Wire

  Wiring (default):
    Relays IN1..IN4 -> GPIO 32, 33, 25, 26
    INA219 SDA -> GPIO 21, SCL -> GPIO 22, VCC -> 3.3V, GND -> GND
    INA219 addresses: 0x40, 0x41, 0x44, 0x45 (set with A0/A1 solder jumpers)
    Each INA219 sits in series with its load: supply -> relay -> VIN+ -> VIN- -> load
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_INA219.h>

// ==========================================
// 1. CONFIGURATION
// ==========================================

// Wi-Fi access point. CHANGE THE PASSWORD (minimum 8 characters).
const char* WIFI_SSID     = "Smart_Load_System";
const char* WIFI_PASSWORD = "ChangeMe1234";

// false = simulation (estimated power), true = real INA219 measurement
const bool USE_REAL_SENSORS = false;

// false = relays are not driven, true = relays are driven
const bool USE_PHYSICAL_RELAYS = false;

const bool RELAY_ACTIVE_LOW = true;

// Safe GPIOs (avoid 0, 2, 5, 12, 14, 15 which have boot-time behavior)
const int RELAY_PINS[4] = { 32, 33, 25, 26 };

const uint8_t INA_ADDRESSES[4] = { 0x40, 0x41, 0x44, 0x45 };

const int I2C_SDA = 21;
const int I2C_SCL = 22;

// ==========================================
// 2. LOAD CONFIGURATION
// ==========================================

// Priority: 1 = High, 2 = Medium, 3 = Low

struct Load {
  const char* name;
  int priority;
  float estimatedPower;   // watts (learned from measurement in real mode)
  float measuredPower;    // watts (current reading, 0 when OFF)
  bool active;
  bool autoShed;
  bool manuallyDisabled;
  bool sensorOk;
  int relayPin;
};

const int LOAD_COUNT = 4;

Load loads[LOAD_COUNT] = {
  {"LED 1", 1, 1.0,  0, true, false, false, false, RELAY_PINS[0]},
  {"LED 2", 2, 1.0,  0, true, false, false, false, RELAY_PINS[1]},
  {"LED 3", 3, 1.0,  0, true, false, false, false, RELAY_PINS[2]},
  {"DC Fan", 3, 15.0, 0, true, false, false, false, RELAY_PINS[3]}
};

const int DEFAULT_PRIORITY[LOAD_COUNT] = { 1, 2, 3, 3 };

Adafruit_INA219 ina[LOAD_COUNT] = {
  Adafruit_INA219(INA_ADDRESSES[0]),
  Adafruit_INA219(INA_ADDRESSES[1]),
  Adafruit_INA219(INA_ADDRESSES[2]),
  Adafruit_INA219(INA_ADDRESSES[3])
};

// ==========================================
// 3. SYSTEM VARIABLES
// ==========================================

WebServer server(80);
Preferences prefs;

const float DEFAULT_LIMIT  = 15.0;
const float MAX_LIMIT      = 1000.0;
const float RESTORE_MARGIN = 2.0;

float powerLimit = DEFAULT_LIMIT;
float totalPower = 0.0;

double energyWh = 0.0;
double disconnectedEnergyWh = 0.0;

unsigned long lastEnergyUpdate = 0;
unsigned long lastSwitchTime   = 0;
unsigned long lastSensorRead   = 0;

const unsigned long SWITCH_DELAY    = 2000;
const unsigned long SENSOR_INTERVAL = 500;

// ==========================================
// 4. PERSISTENT SETTINGS
// ==========================================

void saveSettings() {
  prefs.begin("slm", false);
  prefs.putFloat("limit", powerLimit);
  for (int i = 0; i < LOAD_COUNT; i++) {
    prefs.putInt(("p" + String(i)).c_str(), loads[i].priority);
  }
  prefs.end();
}

void loadSettings() {
  prefs.begin("slm", true);
  float l = prefs.getFloat("limit", DEFAULT_LIMIT);
  if (l >= 0 && l <= MAX_LIMIT) powerLimit = l;
  for (int i = 0; i < LOAD_COUNT; i++) {
    int p = prefs.getInt(("p" + String(i)).c_str(), DEFAULT_PRIORITY[i]);
    if (p >= 1 && p <= 3) loads[i].priority = p;
  }
  prefs.end();
}

// ==========================================
// 5. RELAY CONTROL
// ==========================================

int relayLevel(bool on) {
  if (RELAY_ACTIVE_LOW) return on ? LOW : HIGH;
  return on ? HIGH : LOW;
}

void setRelay(int index, bool state) {
  if (!USE_PHYSICAL_RELAYS) return;
  digitalWrite(loads[index].relayPin, relayLevel(state));
}

void setLoadState(int index, bool state) {
  loads[index].active = state;
  setRelay(index, state);
}

// ==========================================
// 6. SENSING AND POWER CALCULATION
// ==========================================

void initSensors() {
  if (!USE_REAL_SENSORS) return;

  Wire.begin(I2C_SDA, I2C_SCL);

  for (int i = 0; i < LOAD_COUNT; i++) {
    loads[i].sensorOk = ina[i].begin(&Wire);
    Serial.print("INA219 #");
    Serial.print(i);
    Serial.print(" (0x");
    Serial.print(INA_ADDRESSES[i], HEX);
    Serial.print("): ");
    Serial.println(loads[i].sensorOk ? "OK" : "NOT FOUND");
  }
}

// Reads sensors (or uses estimates) and updates per-load and total power.
void readPower() {

  totalPower = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {

    if (!loads[i].active) {
      loads[i].measuredPower = 0;
      continue;
    }

    if (USE_REAL_SENSORS && loads[i].sensorOk) {

      float mw = ina[i].getPower_mW();

      if (isnan(mw) || mw < 0) {
        // Fail safe: fall back to the last known estimate
        loads[i].measuredPower = loads[i].estimatedPower;
      } else {
        loads[i].measuredPower = mw / 1000.0;

        // Learn the load's real consumption (smoothed) so that
        // shedding and restoring decisions use realistic numbers.
        if (loads[i].measuredPower > 0.05) {
          loads[i].estimatedPower =
            0.8 * loads[i].estimatedPower + 0.2 * loads[i].measuredPower;
        }
      }

    } else {
      loads[i].measuredPower = loads[i].estimatedPower;
    }

    totalPower += loads[i].measuredPower;
  }
}

float calculateDisconnectedPower() {

  float p = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (!loads[i].active) p += loads[i].estimatedPower;
  }

  return p;
}

bool anySensorFault() {

  if (!USE_REAL_SENSORS) return false;

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (!loads[i].sensorOk) return true;
  }

  return false;
}

// ==========================================
// 7. ENERGY STATISTICS
// ==========================================

void updateEnergyStatistics() {

  unsigned long now = millis();

  if (lastEnergyUpdate == 0) {
    lastEnergyUpdate = now;
    return;
  }

  double elapsedHours = (now - lastEnergyUpdate) / 3600000.0;

  energyWh += (double)totalPower * elapsedHours;
  disconnectedEnergyWh +=
    (double)calculateDisconnectedPower() * elapsedHours;

  lastEnergyUpdate = now;
}

void refreshMeasurements() {

  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL || lastSensorRead == 0) {
    updateEnergyStatistics();   // integrate using the previous reading
    readPower();
    lastSensorRead = now;
  }
}

// ==========================================
// 8. PRIORITY MANAGEMENT
// ==========================================

// Picks the load to shed. Takes the lowest-priority group (highest number),
// then the smallest load that clears the overload by itself.
// If none can, it sheds the largest one in that group.
int findLoadToShed(float excess) {

  int worstPriority = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (loads[i].active && loads[i].priority > worstPriority) {
      worstPriority = loads[i].priority;
    }
  }

  if (worstPriority == 0) return -1;

  int bestFit = -1;
  int largest = -1;

  for (int i = 0; i < LOAD_COUNT; i++) {

    if (!loads[i].active || loads[i].priority != worstPriority) continue;

    float p = loads[i].measuredPower;

    if (largest == -1 || p > loads[largest].measuredPower) largest = i;

    if (p >= excess &&
        (bestFit == -1 || p < loads[bestFit].measuredPower)) {
      bestFit = i;
    }
  }

  return (bestFit != -1) ? bestFit : largest;
}

// Restores the highest-priority automatically shed load first.
int findBestLoadToRestore() {

  int selected = -1;

  for (int i = 0; i < LOAD_COUNT; i++) {

    if (loads[i].active || !loads[i].autoShed) continue;

    if (selected == -1 || loads[i].priority < loads[selected].priority) {
      selected = i;
    }
  }

  return selected;
}

// ==========================================
// 9. AUTOMATIC LOAD MANAGEMENT
// ==========================================

void manageLoads() {

  refreshMeasurements();

  unsigned long now = millis();

  if (now - lastSwitchTime < SWITCH_DELAY) return;

  // POWER EXCEEDED: SHED

  if (totalPower > powerLimit) {

    int selected = findLoadToShed(totalPower - powerLimit);

    if (selected != -1) {

      setLoadState(selected, false);
      loads[selected].autoShed = true;
      loads[selected].manuallyDisabled = false;
      loads[selected].measuredPower = 0;

      lastSwitchTime = now;
      readPower();

      Serial.print("Automatically disconnected: ");
      Serial.println(loads[selected].name);
    }

    return;
  }

  // RESTORE

  int selected = findBestLoadToRestore();

  if (selected != -1) {

    float required = totalPower + loads[selected].estimatedPower;
    float safeLimit = powerLimit - RESTORE_MARGIN;

    if (required <= safeLimit) {

      setLoadState(selected, true);
      loads[selected].autoShed = false;

      lastSwitchTime = now;
      readPower();

      Serial.print("Automatically restored: ");
      Serial.println(loads[selected].name);
    }
  }
}

// ==========================================
// 10. DASHBOARD HTML
// ==========================================

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Smart Load Management System</title>
<style>
body{font-family:Arial,sans-serif;background:#eef2f7;margin:0;padding:15px;color:#222}
.container{max-width:850px;margin:auto}
h1{text-align:center;color:#234b80}
.subtitle{text-align:center;color:#666}
.card{background:#fff;padding:20px;margin:15px 0;border-radius:12px;box-shadow:0 2px 8px rgba(0,0,0,.08)}
.stats{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px}
.stat{background:#eaf2ff;padding:15px;border-radius:10px;text-align:center}
.value{font-size:24px;font-weight:bold;color:#234b80}
.load{border:1px solid #ddd;border-radius:10px;padding:15px;margin:12px 0}
button,select,input{padding:10px;margin:5px;border-radius:5px;border:1px solid #ccc;font-size:14px}
button{background:#234b80;color:#fff;cursor:pointer;border:none}
button:hover{background:#17365d}
.on{color:green;font-weight:bold}
.off{color:#c0392b;font-weight:bold}
.notice{background:#fff4d6;padding:12px;border-radius:8px;color:#765500}
.fault{background:#fde0dd;padding:12px;border-radius:8px;color:#8a1c10;display:none}
.message{color:#234b80;font-weight:bold;min-height:20px}
canvas{width:100%;height:180px;background:#fafcff;border-radius:8px}
</style>
</head>
<body>
<div class="container">

<h1>Smart Load Management System</h1>
<p class="subtitle">IoT-Based Priority-Aware Load Management</p>

<p class="notice" id="modeNotice">Loading mode...</p>
<p class="fault" id="faultNotice">Sensor fault: one or more INA219 sensors were not detected. Estimated values are used for those loads.</p>

<div class="card">
<h2>Power Monitoring</h2>
<div class="stats">
<div class="stat"><p>Total Power</p><div class="value" id="power">-- W</div></div>
<div class="stat"><p>Power Limit</p><div class="value" id="limitDisplay">-- W</div></div>
<div class="stat"><p>Energy Used</p><div class="value" id="energy">-- Wh</div></div>
<div class="stat"><p>Disconnected Energy</p><div class="value" id="saved">-- Wh</div></div>
</div>
</div>

<div class="card">
<h2>Power History (last 60 samples)</h2>
<canvas id="chart" width="800" height="180"></canvas>
</div>

<div class="card">
<h2>Power Limit Settings</h2>
<input type="number" id="limitInput" min="0" step="0.5" placeholder="Enter power limit">
<button onclick="updateLimit()">Update Limit</button>
</div>

<div class="card">
<h2>Load Management</h2>
<div id="loadContainer"></div>
</div>

<div class="card">
<h2>System Status</h2>
<h3 id="status">Connecting...</h3>
<p class="message" id="message"></p>
<button onclick="resetSystem()">Reset System</button>
</div>

</div>

<script>
const history = [];
const MAX_POINTS = 60;

function createLoadCards(data) {
  const container = document.getElementById('loadContainer');
  if (container.dataset.created === 'yes') return;

  let html = '';
  data.loads.forEach((load, index) => {
    html += `
      <div class="load">
        <h3>${load.name}</h3>
        <p>Status: <span id="loadStatus${index}">--</span></p>
        <p>Power: <span id="loadPower${index}">--</span> W
           <small id="loadSensor${index}"></small></p>
        <p id="loadReason${index}"></p>
        <label>Priority:</label>
        <select id="priority${index}" onchange="updatePriority(${index})">
          <option value="1">High</option>
          <option value="2">Medium</option>
          <option value="3">Low</option>
        </select>
        <button onclick="toggleLoad(${index})">Toggle ON/OFF</button>
      </div>`;
  });

  container.innerHTML = html;
  container.dataset.created = 'yes';
}

async function apiRequest(url) {
  const response = await fetch(url, { method: 'POST', cache: 'no-store' });
  const result = await response.text();
  if (!response.ok) throw new Error(result || 'Request failed');
  return result;
}

function drawChart(limit) {
  const canvas = document.getElementById('chart');
  const ctx = canvas.getContext('2d');
  const w = canvas.width, h = canvas.height;
  ctx.clearRect(0, 0, w, h);

  let maxV = Math.max(limit * 1.3, 1);
  history.forEach(v => { if (v * 1.1 > maxV) maxV = v * 1.1; });

  const y = v => h - 20 - (v / maxV) * (h - 30);

  ctx.strokeStyle = '#c0392b';
  ctx.setLineDash([6, 4]);
  ctx.beginPath();
  ctx.moveTo(0, y(limit));
  ctx.lineTo(w, y(limit));
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = '#c0392b';
  ctx.font = '12px Arial';
  ctx.fillText('Limit ' + limit.toFixed(1) + ' W', 6, y(limit) - 4);

  if (history.length < 2) return;

  ctx.strokeStyle = '#234b80';
  ctx.lineWidth = 2;
  ctx.beginPath();
  history.forEach((v, i) => {
    const x = (i / (MAX_POINTS - 1)) * w;
    if (i === 0) ctx.moveTo(x, y(v)); else ctx.lineTo(x, y(v));
  });
  ctx.stroke();
  ctx.lineWidth = 1;
}

async function getState() {
  try {
    const response = await fetch('/api/state', { cache: 'no-store' });
    if (!response.ok) throw new Error('Server error');
    const data = await response.json();

    createLoadCards(data);

    document.getElementById('modeNotice').innerText = data.realSensors
      ? 'LIVE MODE: Power is measured by INA219 sensors.'
      : 'SIMULATION MODE: Power values are estimated. Sensors are not connected.';

    document.getElementById('faultNotice').style.display =
      data.sensorFault ? 'block' : 'none';

    document.getElementById('power').innerText = data.power.toFixed(1) + ' W';
    document.getElementById('limitDisplay').innerText = data.limit.toFixed(1) + ' W';
    document.getElementById('energy').innerText = data.energy.toFixed(4) + ' Wh';
    document.getElementById('saved').innerText = data.disconnected.toFixed(4) + ' Wh';

    const limitInput = document.getElementById('limitInput');
    if (document.activeElement !== limitInput) limitInput.value = data.limit;

    data.loads.forEach((load, index) => {
      const status = document.getElementById('loadStatus' + index);
      status.innerText = load.active ? 'ON' : 'OFF';
      status.className = load.active ? 'on' : 'off';

      document.getElementById('loadPower' + index).innerText = load.power.toFixed(2);
      document.getElementById('loadSensor' + index).innerText =
        data.realSensors ? (load.sensorOk ? '(measured)' : '(sensor missing, estimated)') : '(estimated)';

      const priority = document.getElementById('priority' + index);
      if (document.activeElement !== priority) priority.value = load.priority;

      let reason = '';
      if (load.autoShed) reason = 'Automatically disconnected';
      else if (load.manuallyDisabled) reason = 'Manually switched OFF';
      document.getElementById('loadReason' + index).innerText = reason;
    });

    document.getElementById('status').innerText =
      data.power > data.limit
        ? 'Power limit exceeded - managing loads'
        : 'Power consumption within limit';

    history.push(data.power);
    if (history.length > MAX_POINTS) history.shift();
    drawChart(data.limit);

  } catch (error) {
    document.getElementById('status').innerText = 'Unable to connect to ESP32';
  }
}

async function updateLimit() {
  const value = document.getElementById('limitInput').value;
  if (value.trim() === '' || !Number.isFinite(Number(value)) || Number(value) < 0) {
    alert('Enter a valid non-negative power limit.');
    return;
  }
  try {
    await apiRequest('/api/limit?value=' + encodeURIComponent(value));
    showMessage('Power limit updated successfully.');
    await getState();
  } catch (e) { showMessage('Error: ' + e.message); }
}

async function updatePriority(index) {
  const value = document.getElementById('priority' + index).value;
  try {
    await apiRequest('/api/priority?id=' + index + '&value=' + value);
    showMessage('Priority updated successfully.');
    await getState();
  } catch (e) { showMessage('Error: ' + e.message); }
}

async function toggleLoad(index) {
  try {
    await apiRequest('/api/toggle?id=' + index);
    showMessage('Load status updated.');
    await getState();
  } catch (e) { showMessage('Error: ' + e.message); }
}

async function resetSystem() {
  try {
    await apiRequest('/api/reset');
    history.length = 0;
    showMessage('System reset successfully.');
    await getState();
  } catch (e) { showMessage('Error: ' + e.message); }
}

function showMessage(m) { document.getElementById('message').innerText = m; }

getState();
setInterval(getState, 1500);
</script>
</body>
</html>
)rawliteral";

// ==========================================
// 11. API HANDLERS
// ==========================================

bool parseFloatStrict(const String& s, float& out) {

  if (s.length() == 0) return false;

  char* end;
  double v = strtod(s.c_str(), &end);

  if (end == s.c_str() || *end != '\0' || isnan(v) || isinf(v)) return false;

  out = (float)v;
  return true;
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleState() {

  String json;
  json.reserve(900);

  json += "{";
  json += "\"realSensors\":" + String(USE_REAL_SENSORS ? "true" : "false") + ",";
  json += "\"sensorFault\":" + String(anySensorFault() ? "true" : "false") + ",";
  json += "\"power\":" + String(totalPower, 2) + ",";
  json += "\"limit\":" + String(powerLimit, 2) + ",";
  json += "\"energy\":" + String(energyWh, 4) + ",";
  json += "\"disconnected\":" + String(disconnectedEnergyWh, 4) + ",";
  json += "\"loads\":[";

  for (int i = 0; i < LOAD_COUNT; i++) {

    json += "{";
    json += "\"name\":\"" + String(loads[i].name) + "\",";
    json += "\"priority\":" + String(loads[i].priority) + ",";
    json += "\"power\":" + String(loads[i].active ? loads[i].measuredPower
                                                   : loads[i].estimatedPower, 2) + ",";
    json += "\"active\":" + String(loads[i].active ? "true" : "false") + ",";
    json += "\"autoShed\":" + String(loads[i].autoShed ? "true" : "false") + ",";
    json += "\"manuallyDisabled\":" + String(loads[i].manuallyDisabled ? "true" : "false") + ",";
    json += "\"sensorOk\":" + String(loads[i].sensorOk ? "true" : "false");
    json += "}";

    if (i < LOAD_COUNT - 1) json += ",";
  }

  json += "]}";

  server.send(200, "application/json", json);
}

void handleLimit() {

  float newLimit;

  if (!server.hasArg("value") ||
      !parseFloatStrict(server.arg("value"), newLimit)) {
    server.send(400, "text/plain", "Invalid power limit");
    return;
  }

  if (newLimit < 0 || newLimit > MAX_LIMIT) {
    server.send(400, "text/plain", "Power limit out of range");
    return;
  }

  powerLimit = newLimit;
  saveSettings();

  server.send(200, "text/plain", "OK");
}

void handlePriority() {

  if (!server.hasArg("id") || !server.hasArg("value")) {
    server.send(400, "text/plain", "Missing parameters");
    return;
  }

  int id = server.arg("id").toInt();
  int priority = server.arg("value").toInt();

  if (id < 0 || id >= LOAD_COUNT || priority < 1 || priority > 3) {
    server.send(400, "text/plain", "Invalid priority");
    return;
  }

  loads[id].priority = priority;
  saveSettings();

  server.send(200, "text/plain", "OK");
}

void handleToggle() {

  if (!server.hasArg("id")) {
    server.send(400, "text/plain", "Missing load ID");
    return;
  }

  int id = server.arg("id").toInt();

  if (id < 0 || id >= LOAD_COUNT) {
    server.send(400, "text/plain", "Invalid load ID");
    return;
  }

  if (!loads[id].active) {

    if (totalPower + loads[id].estimatedPower > powerLimit) {
      server.send(409, "text/plain",
                  "Cannot turn ON: power limit would be exceeded");
      return;
    }

    setLoadState(id, true);
    loads[id].autoShed = false;
    loads[id].manuallyDisabled = false;

  } else {

    setLoadState(id, false);
    loads[id].autoShed = false;
    loads[id].manuallyDisabled = true;
    loads[id].measuredPower = 0;
  }

  readPower();
  lastSwitchTime = millis();

  server.send(200, "text/plain", "OK");
}

void handleReset() {

  powerLimit = DEFAULT_LIMIT;
  energyWh = 0;
  disconnectedEnergyWh = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {
    loads[i].priority = DEFAULT_PRIORITY[i];
    loads[i].autoShed = false;
    loads[i].manuallyDisabled = false;
    setLoadState(i, true);
  }

  saveSettings();
  readPower();

  lastEnergyUpdate = millis();
  lastSwitchTime = millis() - SWITCH_DELAY;

  server.send(200, "text/plain", "OK");
}

// ==========================================
// 12. SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  loadSettings();

  // Set the safe level BEFORE making the pin an output (no relay glitch)
  if (USE_PHYSICAL_RELAYS) {
    for (int i = 0; i < LOAD_COUNT; i++) {
      digitalWrite(loads[i].relayPin, relayLevel(loads[i].active));
      pinMode(loads[i].relayPin, OUTPUT);
    }
  }

  initSensors();
  readPower();

  WiFi.mode(WIFI_AP);
  bool wifiStarted = WiFi.softAP(WIFI_SSID, WIFI_PASSWORD);

  Serial.println();
  Serial.println("==============================");
  Serial.println("SMART LOAD MANAGEMENT SYSTEM");
  Serial.println("==============================");
  Serial.println(USE_REAL_SENSORS ? "Mode: LIVE (INA219)" : "Mode: SIMULATION");
  Serial.print("Wi-Fi Started: ");
  Serial.println(wifiStarted ? "YES" : "NO");
  Serial.print("Wi-Fi Name: ");
  Serial.println(WIFI_SSID);
  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.softAPIP());
  Serial.println("==============================");

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/state", HTTP_GET, handleState);

  // State-changing requests use POST
  server.on("/api/limit", HTTP_POST, handleLimit);
  server.on("/api/priority", HTTP_POST, handlePriority);
  server.on("/api/toggle", HTTP_POST, handleToggle);
  server.on("/api/reset", HTTP_POST, handleReset);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });

  server.begin();

  lastEnergyUpdate = millis();
  lastSwitchTime = millis() - SWITCH_DELAY;

  manageLoads();
}

// ==========================================
// 13. MAIN LOOP
// ==========================================

void loop() {

  server.handleClient();
  manageLoads();

  delay(10);
}
