
#include <WiFi.h>
#include <WebServer.h>

// ==========================================
// 1. WIFI CONFIGURATION
// ==========================================

const char* WIFI_SSID = "Smart_Load_System";
const char* WIFI_PASSWORD = "12345678";

WebServer server(80);

// ==========================================
// 2. LOAD CONFIGURATION
// ==========================================

// Priority: 1 = High, 2 = Medium, 3 = Low

struct Load {
  const char* name;
  int priority;
  float estimatedPower;
  bool active;
};

Load loads[3] = {
  {"Bulb", 1, 10.0, true},
  {"Fan", 2, 15.0, true},
  {"Motor", 3, 20.0, true}
};

const int LOAD_COUNT = 3;

float powerLimit = 35.0;
const float RESTORE_MARGIN = 2.0;

float totalPower = 0.0;
float energyWh = 0.0;
float avoidedEnergyWh = 0.0;

unsigned long lastEnergyUpdate = 0;
unsigned long lastSwitchTime = 0;

const unsigned long SWITCH_DELAY = 5000;

// ==========================================
// 3. ENERGY CALCULATIONS
// ==========================================

void calculatePower() {
  totalPower = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (loads[i].active) {
      totalPower += loads[i].estimatedPower;
    }
  }
}

float calculateShedPower() {
  float shedPower = 0;

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (!loads[i].active) {
      shedPower += loads[i].estimatedPower;
    }
  }

  return shedPower;
}

void updateEnergyStatistics() {
  unsigned long now = millis();

  if (lastEnergyUpdate == 0) {
    lastEnergyUpdate = now;
    return;
  }

  float elapsedHours =
    (now - lastEnergyUpdate) / 3600000.0;

  calculatePower();

  energyWh += totalPower * elapsedHours;

  avoidedEnergyWh +=
    calculateShedPower() * elapsedHours;

  lastEnergyUpdate = now;
}

// ==========================================
// 4. PRIORITY MANAGEMENT
// ==========================================

int findLowestPriorityActiveLoad() {
  int selected = -1;

  for (int i = 0; i < LOAD_COUNT; i++) {

    if (!loads[i].active) {
      continue;
    }

    if (selected == -1 ||
        loads[i].priority > loads[selected].priority) {
      selected = i;
    }
  }

  return selected;
}

int findBestLoadToRestore() {
  int selected = -1;

  for (int i = 0; i < LOAD_COUNT; i++) {

    if (loads[i].active) {
      continue;
    }

    // Restore the most important disconnected load first.
    if (selected == -1 ||
        loads[i].priority < loads[selected].priority) {
      selected = i;
    }
  }

  return selected;
}

// ==========================================
// 5. AUTOMATIC LOAD MANAGEMENT
// ==========================================

void manageLoads() {
  updateEnergyStatistics();
  calculatePower();

  unsigned long now = millis();

  if (now - lastSwitchTime < SWITCH_DELAY) {
    return;
  }

  // If power exceeds the configured limit,
  // disconnect the lowest-priority active load.

  if (totalPower > powerLimit) {

    int selected = findLowestPriorityActiveLoad();

    if (selected != -1) {
      loads[selected].active = false;
      lastSwitchTime = now;
      calculatePower();
    }

    return;
  }

  // Restore a disconnected load only if there is
  // sufficient power headroom.

  int selected = findBestLoadToRestore();

  if (selected != -1) {

    float requiredPower =
      totalPower + loads[selected].estimatedPower;

    float safeLimit = powerLimit - RESTORE_MARGIN;

    if (requiredPower <= safeLimit) {
      loads[selected].active = true;
      lastSwitchTime = now;
      calculatePower();
    }
  }
}

// ==========================================
// 6. DASHBOARD HTML
// ==========================================

const char INDEX_HTML[] PROGMEM = R"rawliteral(

<!DOCTYPE html>
<html>

<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">

  <title>Smart Load Management</title>

  <style>

    body {
      font-family: Arial, sans-serif;
      background: #eef2f7;
      margin: 0;
      padding: 20px;
      color: #222;
    }

    .container {
      max-width: 850px;
      margin: auto;
    }

    h1 {
      color: #234b80;
      text-align: center;
    }

    .subtitle {
      text-align: center;
      color: #666;
    }

    .card {
      background: white;
      padding: 20px;
      margin: 15px 0;
      border-radius: 12px;
      box-shadow: 0 2px 8px rgba(0,0,0,0.08);
    }

    .stats {
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(150px, 1fr));
      gap: 12px;
    }

    .stat {
      background: #eaf2ff;
      padding: 15px;
      border-radius: 10px;
      text-align: center;
    }

    .value {
      font-size: 25px;
      font-weight: bold;
      color: #234b80;
    }

    .load {
      border: 1px solid #ddd;
      border-radius: 10px;
      padding: 15px;
      margin: 10px 0;
    }

    button, select, input {
      padding: 9px;
      margin: 5px;
      border-radius: 5px;
      border: 1px solid #ccc;
    }

    button {
      background: #234b80;
      color: white;
      cursor: pointer;
      border: none;
    }

    button:hover {
      background: #17365d;
    }

    .on {
      color: green;
      font-weight: bold;
    }

    .off {
      color: #c0392b;
      font-weight: bold;
    }

    .notice {
      background: #fff4d6;
      padding: 12px;
      border-radius: 8px;
      color: #765500;
    }

  </style>
</head>

<body>

<div class="container">

  <h1>Smart Load Management System</h1>

  <p class="subtitle">
    IoT-Based Priority-Aware Load Management
  </p>

  <p class="notice">
    Simulation Mode: Power values are estimated.
    Actual PZEM readings are not connected.
  </p>

  <div class="card">

    <h2>Power Monitoring</h2>

    <div class="stats">

      <div class="stat">
        <p>Total Power</p>
        <div class="value" id="power">0 W</div>
      </div>

      <div class="stat">
        <p>Power Limit</p>
        <div class="value" id="limitDisplay">0 W</div>
      </div>

      <div class="stat">
        <p>Energy Used</p>
        <div class="value" id="energy">0 Wh</div>
      </div>

      <div class="stat">
        <p>Estimated Avoided Energy</p>
        <div class="value" id="saved">0 Wh</div>
      </div>

    </div>

  </div>

  <div class="card">

    <h2>Power Limit Settings</h2>

    <input
      type="number"
      id="limitInput"
      min="0"
      step="1"
      placeholder="Enter power limit">

    <button onclick="updateLimit()">
      Update Limit
    </button>

  </div>

  <div class="card">

    <h2>Load Management</h2>

    <div id="loadContainer"></div>

  </div>

  <div class="card">

    <h2>System Status</h2>

    <h3 id="status">Monitoring...</h3>

    <button onclick="resetSystem()">
      Reset System
    </button>

  </div>

</div>

<script>

async function getState() {

  try {

    const response = await fetch('/api/state');
    const data = await response.json();

    document.getElementById('power').innerText =
      data.power.toFixed(1) + ' W';

    document.getElementById('limitDisplay').innerText =
      data.limit.toFixed(1) + ' W';

    document.getElementById('energy').innerText =
      data.energy.toFixed(3) + ' Wh';

    document.getElementById('saved').innerText =
      data.avoided.toFixed(3) + ' Wh';

    document.getElementById('limitInput').value =
      data.limit;

    let html = '';

    data.loads.forEach((load, index) => {

      html += `
        <div class="load">

          <h3>${load.name}</h3>

          <p>
            Status:
            <span class="${load.active ? 'on' : 'off'}">
              ${load.active ? 'ON' : 'OFF'}
            </span>
          </p>

          <p>Estimated Power: ${load.power} W</p>

          <label>Priority:</label>

          <select
            id="priority${index}"
            onchange="updatePriority(${index})">

            <option value="1"
              ${load.priority == 1 ? 'selected' : ''}>
              High
            </option>

            <option value="2"
              ${load.priority == 2 ? 'selected' : ''}>
              Medium
            </option>

            <option value="3"
              ${load.priority == 3 ? 'selected' : ''}>
              Low
            </option>

          </select>

          <button onclick="toggleLoad(${index})">
            Toggle Load
          </button>

        </div>
      `;

    });

    document.getElementById('loadContainer').innerHTML = html;

    let status = 'Power consumption within limit';

    if (data.power > data.limit) {
      status = 'Power limit exceeded';
    }

    document.getElementById('status').innerText = status;

  } catch (error) {
    document.getElementById('status').innerText =
      'Unable to connect to ESP32';
  }

}

async function updateLimit() {

  const value = document.getElementById('limitInput').value;

  if (value === '' || Number(value) < 0) {
    alert('Enter a valid power limit');
    return;
  }

  await fetch('/api/limit?value=' + encodeURIComponent(value));

  getState();
}

async function updatePriority(index) {

  const value =
    document.getElementById('priority' + index).value;

  await fetch(
    '/api/priority?id=' + index + '&value=' + value
  );

  getState();
}

async function toggleLoad(index) {

  const response = await fetch('/api/toggle?id=' + index);
  const result = await response.text();

  if (result !== 'OK') {
    alert(result);
  }

  getState();
}

async function resetSystem() {

  await fetch('/api/reset');

  getState();
}

getState();

setInterval(getState, 2000);

</script>

</body>
</html>

)rawliteral";

// ==========================================
// 7. API HANDLERS
// ==========================================

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleState() {

  updateEnergyStatistics();
  calculatePower();

  String json = "{";

  json += "\"power\":" + String(totalPower, 2) + ",";
  json += "\"limit\":" + String(powerLimit, 2) + ",";
  json += "\"energy\":" + String(energyWh, 4) + ",";
  json += "\"avoided\":" + String(avoidedEnergyWh, 4) + ",";
  json += "\"loads\":[";

  for (int i = 0; i < LOAD_COUNT; i++) {

    json += "{";

    json += "\"name\":\"";
    json += loads[i].name;
    json += "\",";

    json += "\"priority\":";
    json += String(loads[i].priority);
    json += ",";

    json += "\"power\":";
    json += String(loads[i].estimatedPower, 1);
    json += ",";

    json += "\"active\":";
    json += loads[i].active ? "true" : "false";

    json += "}";

    if (i < LOAD_COUNT - 1) {
      json += ",";
    }
  }

  json += "]}";

  server.send(200, "application/json", json);
}

void handleLimit() {

  if (server.hasArg("value")) {

    float newLimit = server.arg("value").toFloat();

    if (newLimit < 0) {
      server.send(400, "text/plain", "Invalid limit");
      return;
    }

    powerLimit = newLimit;
    manageLoads();

    server.send(200, "text/plain", "OK");
    return;
  }

  server.send(400, "text/plain", "Missing limit");
}

void handlePriority() {

  if (!server.hasArg("id") || !server.hasArg("value")) {
    server.send(400, "text/plain", "Missing parameters");
    return;
  }

  int id = server.arg("id").toInt();
  int priority = server.arg("value").toInt();

  if (id < 0 || id >= LOAD_COUNT ||
      priority < 1 || priority > 3) {

    server.send(400, "text/plain", "Invalid priority");
    return;
  }

  updateEnergyStatistics();

  loads[id].priority = priority;

  manageLoads();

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

  updateEnergyStatistics();
  calculatePower();

  if (!loads[id].active) {

    if (totalPower + loads[id].estimatedPower > powerLimit) {
      server.send(409, "text/plain",
                  "Cannot turn ON: power limit would be exceeded");
      return;
    }

    loads[id].active = true;

  } else {

    loads[id].active = false;
  }

  lastSwitchTime = millis();

  server.send(200, "text/plain", "OK");
}

void handleReset() {

  updateEnergyStatistics();

  powerLimit = 35.0;
  energyWh = 0;
  avoidedEnergyWh = 0;

  loads[0].priority = 1;
  loads[1].priority = 2;
  loads[2].priority = 3;

  for (int i = 0; i < LOAD_COUNT; i++) {
    loads[i].active = true;
  }

  calculatePower();

  lastSwitchTime = millis() - SWITCH_DELAY;

  manageLoads();

  server.send(200, "text/plain", "OK");
}

// ==========================================
// 8. SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  calculatePower();

  WiFi.softAP(WIFI_SSID, WIFI_PASSWORD);

  Serial.println();
  Serial.println("Smart Load Management System");
  Serial.println("Simulation Mode Started");

  Serial.print("Wi-Fi Name: ");
  Serial.println(WIFI_SSID);

  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", HTTP_GET, handleRoot);

  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/limit", HTTP_GET, handleLimit);
  server.on("/api/priority", HTTP_GET, handlePriority);
  server.on("/api/toggle", HTTP_GET, handleToggle);
  server.on("/api/reset", HTTP_GET, handleReset);

  server.begin();

  lastEnergyUpdate = millis();
  lastSwitchTime = millis() - SWITCH_DELAY;

  manageLoads();
}

// ==========================================
// 9. MAIN LOOP
// ==========================================

void loop() {

  server.handleClient();

  manageLoads();

  delay(10);
}
