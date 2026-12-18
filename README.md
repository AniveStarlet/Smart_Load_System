# IoT-Based Priority-Aware Smart Load Management System

An ESP32-based prototype that monitors AC power consumption and automatically sheds or restores electrical loads by priority when a user-defined power limit is exceeded.

## Status

The current firmware uses **simulated** power values and load states. PZEM sensor integration and physical relay control are in progress. The dashboard does not yet show measured power.

## How It Works

1. **Monitoring:** a PZEM energy meter measures AC power.
2. **Processing:** the ESP32 reads the measurements.
3. **Priority management:** the user assigns priorities to loads from a web dashboard.
4. **Automatic load shedding:** when power exceeds the limit, the lowest-priority active load is disconnected.
5. **Restoration:** when capacity is available again, loads are restored in priority order.

## Priority Levels

| Priority | Level  | Meaning                                    |
|----------|--------|--------------------------------------------|
| 1        | High   | Must stay ON whenever possible             |
| 2        | Medium | Can be disconnected if necessary           |
| 3        | Low    | Disconnected first when the limit is hit   |

## Hardware

- ESP32 development board
- PZEM energy meter (AC power measurement)
- 4 individual 5V relay modules
- 2 AC bulbs, 1 DC fan, 1 DC motor (3V)
- LEDs, buzzer, breadboard, jumper wires

### Pin Mapping

| ESP32 Pin      | Connection   |
|----------------|--------------|
| GPIO 25        | Relay 1 IN   |
| GPIO 26        | Relay 2 IN   |
| GPIO 27        | Relay 3 IN   |
| GPIO 14        | Relay 4 IN   |
| GPIO 16 (RX2)  | PZEM TX      |
| GPIO 17 (TX2)  | PZEM RX      |

### Relay Assignment

| Relay   | Load       |
|---------|------------|
| Relay 1 | AC Bulb 1  |
| Relay 2 | AC Bulb 2  |
| Relay 3 | DC Fan     |
| Relay 4 | DC Motor   |

## Running the Dashboard

1. Upload `SmartLoadManagement.ino` to the ESP32 using the Arduino IDE.
2. On your laptop, connect to the Wi-Fi network `Smart_Load_System`.
3. Open `http://192.168.4.1` in a browser.

Dashboard features: power limit setting, priority selection, manual ON/OFF control, automatic shedding and restoration, power display, energy statistics and alerts.

## Limitations

- A single PZEM measures combined AC power, not per-appliance consumption.
- The DC fan and motor are not included in the PZEM measurement.
- Load power values in the software are demonstration estimates.
- No energy savings are claimed without measurements.

## Safety

AC mains wiring must be done by qualified supervisors in an enclosed, insulated setup. Do not assemble exposed mains wiring.

## Remaining Work

- Integrate real PZEM readings
- Integrate physical relay control
- Verify relay logic-level compatibility with the ESP32's 3.3V pins
- Demonstrate priority-based shedding and restoration on hardware