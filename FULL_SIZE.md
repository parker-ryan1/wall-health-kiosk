# The full-size kiosk

The first design: a 27-inch screen, eight medicines, six tubes a lane, and a metal cabinet. It costs far more than the prototype: the screen alone was listed at about $1,342.
Its 3D model is under Version history in the model's page. The software is the same. [README.md](README.md) covers everything else.

- Demo: `python demo.py --full`
- Dispenser: `pio run -e full -t upload`
- In `kiosk.env`: `KIOSK_LANES=8`, `KIOSK_TUBES=6`, and the addresses of a Bluetooth blood pressure monitor and thermometer (`KIOSK_BP_ADDRESS`, `KIOSK_TEMP_ADDRESS`)

## Wiring

The model's shopping list has the parts. Do this with the power unplugged. All of it is 12 V or less: keep mains power out of the box.

**Power.** Use a Mean Well GSM120A12-R7B (12 V, 8.5 A, medical type). Don't cut its cord: it plugs into a KYCON KPPX-4P socket inside. Check the socket's pins with a meter.

| From | To |
|---|---|
| Socket 12 V | 5 A main fuse, then to the three below |
| 12 V | 3 A fuse, then the Elo screen's plug (5.5 × 2.1 mm, center positive: check it) |
| 12 V | Pololu D36V50F5 (5 V), then Raspberry Pi 5 pins 2 and 4 (5 V) and 6 (ground) |
| 12 V | 3 A fuse, door switch (one pole), Pololu D36V50F6 (6 V), then the Waveshare servo adapter |

Opening the door cuts the servos' power by wire, whatever the software does. On the Pi, set `usb_max_current_enable=1` in `/boot/firmware/config.txt`, as it can't tell what supply it has.

**Controller (ESP32-S3-DevKitC-1)**

| ESP32 pin | Goes to |
|---|---|
| UART USB port | Raspberry Pi USB (also powers it) |
| GPIO4 | Side button, other side to ground |
| GPIO5 | Door switch, second pole, to ground when the door is **shut** |
| GPIO6, 7 | Drop beam receivers 1 and 2 (white wire) |
| GPIO15 | Tray beam receiver |
| GPIO10, 11, 12 | Beam senders 1, 2 and tray (red wire). Black wires to ground, receivers' red to 3V3 |
| GPIO1, 2, 13, 14, 21, 39, 40, 41 | Wheel magnet sensors 1 to 8. They pull low when the wheel is home |
| GPIO8, 9 | DS3231 clock SDA, SCL, plus 3V3, ground and its battery |
| GPIO16 | Servo regulator EN, with a 1 kΩ resistor from EN to ground so it stays off during a restart |
| GPIO17, 18 | Servo adapter RX, TX |
| GPIO42 | Button lamp, through its resistor or a transistor |

Check with a meter that EN is under 1.2 V when GPIO16 is off, and over 1.35 V when it's on.

**Raspberry Pi:** Camera Module 3 on its ribbon, screen on HDMI and USB, reSpeaker Lite on USB through the mic switch. Speakers go to the reSpeaker.
That switch cuts the mic's power, so it **silences the speakers too**.
