# IntelliClimate Monitoring System

A comprehensive IoT-based environment monitoring system built on ESP32-C3 with temperature/humidity sensing, OLED display, alert system, and cloud integration via ESP RainMaker.

## Key Applications:
- Smart home climate monitoring
- Server room/IT infrastructure monitoring
- Greenhouse/agriculture environment control
- Laboratory/storage facility monitoring
- Industrial environment sensing

## Features
1. Sensor Monitoring
- Real-time temperature & humidity sensing using DHT22
- High accuracy: ±0.5°C temperature, ±2-5% humidity
- Automatic sensor readings every 10 seconds

2. Display Interface
- SSD1306 OLED display (128x64) for local monitoring
- Shows temperature, humidity, and system status
- Real-time alarm notifications

3. Alert System
- Configurable temperature thresholds (20°C - 35°C)
- Configurable humidity thresholds (30% - 90%)
- Visual alerts: Red LED blinking during alarms
- Audible alerts: Buzzer patterns for different conditions
- Green LED indicates normal operation

4. Cloud Integration
- ESP RainMaker for IoT cloud connectivity
- Remote monitoring via RainMaker mobile app
- Real-time data streaming to cloud
- Remote control of LEDs and buzzer
- OTA (Over-the-Air) updates support

5. Advanced Features
- Manual override capability via RainMaker
- Scheduled monitoring and alerts
- Data insights and logging via ESP Insights
- WiFi provisioning with QR code/Bluetooth
