
# IoT-Based Priority-Aware Smart Load Management System

## Project Overview

The IoT-Based Priority-Aware Smart Load Management System is designed to monitor electrical power consumption and manage connected electrical loads according to user-defined priorities.

The system uses an ESP32 microcontroller to host a Wi-Fi-based dashboard and execute a priority-based load management algorithm.

When the total power consumption exceeds a predefined limit, the system disconnects the lowest-priority active load. It can also restore disconnected loads when sufficient power capacity becomes available.

## Objectives

- Monitor electrical power consumption.
- Manage multiple electrical loads based on priority.
- Automatically disconnect low-priority loads when the power limit is exceeded.
- Restore loads when sufficient power capacity becomes available.
- Allow users to configure priorities and power limits.
- Provide a web-based interface for monitoring and control.

## Hardware Components

1. ESP32 Development Board
2. PZEM Energy Meter
3. 4-Channel Relay Module
4. AC Bulbs with Holders
5. DC Fan
6. DC Motor
7. LEDs
8. Buzzer
9. Breadboard
10. Jumper Wires

## Software Requirements

- Arduino IDE
- ESP32 Board Package
- C++ (Arduino Framework)
- HTML
- CSS
- JavaScript

## System Architecture

Laptop Dashboard
       |
       | Wi-Fi
       |
      ESP32
       |
   Load Management
     Algorithm
       |
   Relay Module
       |
 Connected Loads

The PZEM energy meter will provide power measurements to the ESP32 in the hardware-integrated version.

## Working Principle

1. The ESP32 creates a Wi-Fi access point.
2. The user connects a laptop to the ESP32 network.
3. The user opens the web dashboard.
4. Load priorities and the power limit can be configured.
5. The system monitors the power consumption.
6. If the configured power limit is exceeded, the lowest-priority active load is disconnected.
7. Disconnected loads can be restored when sufficient power capacity is available.

## Priority Levels

- High Priority: 1
- Medium Priority: 2
- Low Priority: 3

A higher numerical value indicates a lower priority.

## Current Implementation Status

The initial software prototype includes:

- ESP32 Wi-Fi access point.
- Web-based dashboard.
- User-configurable power limit.
- User-configurable load priorities.
- Automatic load disconnection.
- Automatic load restoration.
- Manual load controls.
- Energy consumption calculations.

## Simulation Mode

The current software prototype uses estimated load power values to demonstrate the load management algorithm.

Actual power measurement and physical relay control will be integrated after the PZEM energy meter and relay module are connected.

The estimated energy and avoided-energy values are simulation outputs, not verified electrical measurements.

## Future Enhancements

- Integration of real-time PZEM power measurements.
- Physical relay-based load switching.
- Improved energy monitoring.
- Real-time alerts and notifications.
- Testing with multiple electrical loads.

## Team Project

Developed as part of the Make-a-Thon on IoT-Based Smart Load Management.
