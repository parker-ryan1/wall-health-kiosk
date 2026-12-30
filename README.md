# Wall health kiosk

![The wall kiosk](images/wall-health-kiosk.png)

A wall box with a touchscreen, camera, mic, speakers, blood pressure monitor, thermometer and a locked dispenser for
over-the-counter medicines. This is the **under-$500 prototype**: a 15.6-inch screen, two medicines, room for four (adding more needs a new printed chute), and parts for a Phrozen Sonic Mega 8K V2.
The first, full-size design is in [FULL_SIZE.md](FULL_SIZE.md). 3D model, build steps and shopping list: https://claude.ai/artifact/YAEs5yat7p7QheeAc9hfZc

**This is a design and a working demo, not a finished medical product.** No part of it has been built. Read "Before anyone uses it".

## Try the demo

Needs Python 3.12 and g++. No hardware, accounts or keys.

    python -m pip install "fastapi>=0.115" "uvicorn[standard]>=0.30" "cryptography>=43" "httpx>=0.27" "numpy>=2"
    python demo.py

Open http://localhost:8080. The panel on the right plays the part of your hands: press the side button, take the tube, open the
service door, jam a wheel. The dispenser is simulated, but runs the real controller's rules. `python demo.py --full` shows all eight medicines.

## How it decides about medicine

The dispenser has its own small computer (ESP32). It alone decides. The touchscreen can only ask, and the AI can't even ask.

A dose drops only if all of these are true:

- The person's own PIN is right. A face can suggest a name, but never replaces the PIN.
- They're 12 or older. Under 12 is always refused. Ages 12 to 17 also need an adult's PIN.
- Their profile has no allergy to it, and no condition, pregnancy or medicine that its label says to ask a doctor about (unless an adult has recorded that a doctor said yes).
- They answered no to the label's warning questions.
- Enough time has passed, and they're under the 24-hour and days-in-a-row limits. Ibuprofen and naproxen count together.
- The stock is in date, the box is at 2 to 30 °C, the clock is good, every sensor answers and the pickup hatch is empty and turned all the way back.
- Someone presses the real button on the side within 30 seconds.

The dose is logged before the wheel moves. If anything goes wrong (jam, no drop, two tubes, a wheel moved by hand, a power cut), it locks
until someone opens the door with the key and clears it. A doubtful dose counts as taken.

The prototype has lanes 1 and 2, with four tubes each. Doses of the others, taken elsewhere, still count if you tell the kiosk.

| Lane | Medicine | A tube holds | Shortest gap | Most in 24 h | Days in a row |
|---|---|---|---|---|---|
| 1 | Ibuprofen 200 mg | 1 | 4 h | 6 | 10 |
| 2 | Acetaminophen 325 mg | 2 | 4 h | 10 | 10 |
| 3 | Naproxen sodium 220 mg | 1 | 8 h | 3 | 10 |
| 4 | Cetirizine 10 mg | 1 | 24 h | 1 | no limit |
| 5 | Famotidine 20 mg | 1 | 10 h* | 2 | 14 |
| 6 | Calcium carbonate 750 mg | 2 | 2 h* | 6 | 14 |
| 7 | Loperamide 2 mg | 1 | 1 h* | 4 | 2 |
| 8 | Guaifenesin 400 mg | 1 | 4 h | 6 | 7 |

\* The label gives no gap, so this is my choice. The rest comes from the Drug Facts labels listed under Sources. The table is in
`controller/src/medicines.h`, and the screen's wording is in `kiosk/medicines.py`. **Have a pharmacist check both.** If you buy another brand or strength, change them.

## What it costs

US prices looked up in December 2026, before tax and shipping. **~** means I estimated it.

| Part | Price |
|---|---|
| 15.6-inch 1080p touch monitor, portable type | $89 |
| Used Dell Wyse 5070 mini PC, 4 GB, with its power adapter | $68 |
| Logitech C270 webcam (its microphone is used too) | $24 |
| ESP32-S3-DevKitC-1 (Adafruit 5312) | $16 |
| 2 Waveshare SC09 servos, $9 each, and a Waveshare Bus Servo Adapter (A) | $23 |
| DS3231 clock (Adafruit 5188) and CR1220 battery | $15 |
| 3 pairs of light beams (Adafruit 2167), 2 magnet sensors (Adafruit 158) | $13 |
| Pololu 2810 power switch, USB-C breakout (Adafruit 4090) | $8 |
| Omron BP7100 blood pressure monitor | $37 |
| Basic digital thermometer for the mouth, with a case (Walmart listed the Equate one at $5.74) | $6 |
| 2 bottles of ABS-like resin, 1 kg each | $38 |
| Two-port USB-C charger, safety-listed (UL or ETL) | ~$15 |
| DisplayPort to HDMI adapter (the monitor usually comes with the rest of the cable) | ~$7 |
| Key lock $7, door catch $4, door switch, side button and camera switch $8 | ~$19 |
| Plywood $10, screws, wire and fuse $18, magnets $3, pins and hinge screws $4, small quiet 5 V fan $6 | ~$41 |
| Cord cover $6, tamper-resistant screws $3 | ~$9 |
| **Total** | **$428** |

Tax (about $34) and shipping (about $25) would bring it to **about $487**, going by my estimates of both. One more bottle of resin (about $19) for failed prints would add to that. Check the screen and PC prices first. Already have a blood pressure monitor, thermometer, webcam or resin? Leave them out.
Each extra medicine lane needs about $11 of parts, plus resin, and the first extra one needs a wider chute.

## Wiring

Do this with everything unplugged. Nothing in the box is above 20 V. Keep the PC's adapter and the charger **outside** the box, and never bring mains power in.

| From | To |
|---|---|
| PC's own adapter | Mini PC |
| Charger port 1 | Monitor's USB-C power socket |
| Charger port 2 | USB-C breakout, 2 A fuse, door switch (one pole), Pololu 2810 VIN. Its VOUT goes to the servo adapter's power input |
| PC DisplayPort | Adapter, then the monitor's HDMI |
| PC USB | Monitor's touch cable, ESP32's UART port, and the webcam through the camera switch (which cuts its 5 V wire) |

The fan runs from the breakout's 5 V, after the fuse and before the door switch, so it never stops. It blows out of the computer's space.

Opening the door cuts the servos' power by wire, whatever the software does. The camera switch turns off the camera **and** the microphone. The monitor's own speakers do the sound.

**Try the servo adapter on your desk first.** Its page gives 9 to 12.6 V for a bigger kind of servo. The SC09 takes 4.8 to 8.4 V, so never feed it 12 V. I couldn't confirm that the adapter works from 5 V.

| ESP32 pin | Goes to |
|---|---|
| GPIO4 | Side button, other side to ground |
| GPIO5 | Door switch, second pole, to ground when the door is **shut** |
| GPIO6, 7, 15 | Beam receivers, white wire: drop 1, drop 2, hatch |
| GPIO10, 11, 12 | Beam senders, red wire: drop 1, drop 2, hatch. Black wires to ground, receivers' red to 3V3 |
| GPIO1, 2 | Magnet sensors 1 and 2, output pin only. They need **5 V** for power (the ESP32's 5V pin), and no resistor to 5 V |
| GPIO8, 9 | Clock SDA, SCL, plus 3V3 and ground |
| GPIO16 | Pololu 2810 ON pin, with its slide switch at OFF, and 10 kΩ from ON to ground |
| GPIO17, 18 | Servo adapter RX, TX. Join the grounds |
| GPIO42 | Button lamp, through its resistor (leave out if your button has none) |

Before you connect a servo, check with a meter that its power is off when the ESP32 starts, and off when the door is open.
The magnet sensors only see a magnet's south pole. Test each magnet before you glue it in.

## Set up the real box

1. **Dispenser:** in `controller/`, run `pio run -t upload`. If you add lanes, change `LANES_FITTED` in `platformio.ini` and `KIOSK_LANES` below. Set each servo's ID to its lane number, one at a time. Then set `SERVO_HOME` in `main.cpp` so the pockets face up.
2. **Mini PC:** install Debian with a desktop, copy this folder over, make a virtual environment and `pip install -r requirements.txt`. Turn the screen upright in the display settings.
3. **AI:** `ant auth login   # or set ANTHROPIC_API_KEY, ant CLI: https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart`.
   For a box that runs on its own, a key is the better fit.
4. **Settings:** make `kiosk.env` with the lines you need:

       KIOSK_CONTROLLER_PORT=/dev/ttyUSB0
       KIOSK_LANES=2                # and KIOSK_TUBES=4
       KIOSK_MYCHART_BASE=          # your hospital's FHIR address
       KIOSK_MYCHART_CLIENT_ID=
       KIOSK_VOSK_MODEL=            # folder of a Vosk speech model
       KIOSK_FACE_MODELS=           # folder with the two OpenCV Zoo files named in kiosk/faces.py
       KIOSK_TELEHEALTH_URL=        # your clinic's video page
       KIOSK_CALL_HOST=             # with KIOSK_CALL_CERT and KIOSK_CALL_KEY, turns on family video calls

5. **Body tracking for the highlights:** put MediaPipe's `@mediapipe/tasks-vision` package in `kiosk/web/vendor/tasks-vision/` and `pose_landmarker_lite.task` in
   `kiosk/web/vendor/`. Without them, the screen shows an outline to line yourself up with.
6. **Start it:** `python -m kiosk`, then `chromium --kiosk --disable-popup-blocking --use-fake-ui-for-media-stream http://localhost:8080`. The last switch lets every page use the camera, so give that
   Chromium its own user profile, and use it for nothing else. Start both when the PC starts.
7. **First time:** unlock the door, press Home, then Service. Set the clock, add people, add stock, add your address.

## MyChart

The kiosk uses MyChart's official sign-in (SMART on FHIR). You sign in on the hospital's own page each time. The kiosk never sees the password and forgets the connection when you leave.
You have to register the app yourself:

1. Make a free account at https://fhir.epic.com and create a **patient-facing, read-only** app. Ask for Patient, AllergyIntolerance, MedicationRequest and Condition (read).
2. Set the return address to `http://localhost:8080/mychart/callback`. Production apps need https, so Epic may not accept this beyond testing. Ask them.
3. Test with the non-production client ID, Epic's made-up patients and `KIOSK_MYCHART_BASE=https://fhir.epic.com/interconnect-fhir-oauth/api/FHIR/R4`.
4. Mark it ready for production, then find your hospital's address at https://open.epic.com/MyApps/Endpoints. Hospitals can take time to pick it up, and can say no.

Other apps that use SMART on FHIR should work the same way. Apple Health, pharmacy and fitness apps don't, and each needs its own work.
If the record lists something your kiosk profile lacks, the kiosk refuses medicine for that visit. It only spots common words, so don't count on it.

## Privacy

- **On this box only:** faces (as 128 numbers, only if you turn it on), speech to text, body tracking, readings (only if you turn it on), names. They're encrypted on disk.
  The key is on the same disk, so this doesn't protect against someone who steals the whole box. Turn on disk encryption when you install Debian.
- **Sent to Claude, only for adults who turn it on:** what you type or say, a spot you tap, and a reading if you tick the box. Never a name, face, picture or profile.
  Claude Opus 5.6 needs Anthropic to keep requests for 30 days. If it declines a question, Anthropic may pass it to another Claude model (`fallbacks` in `kiosk/ai.py`).
- **The shutter and the camera switch are physical.** No software can undo them. The switch cuts the mic too.

## Tests

    cd controller/test
    g++ -std=gnu++17 -O2 -Wall -Wextra -o test_dispenser test_dispenser.cpp && ./test_dispenser
    g++ -std=gnu++17 -O2 -Wall -Wextra -o test_prototype test_prototype.cpp && ./test_prototype
    cd ../..
    python -m pytest tests -q
    node --test tests/spots.test.mjs

## Before anyone uses it

**Not tested at all:** anything physical. No real servo, beam, lock, tube, screen, monitor, thermometer or camera. Nor real Claude, MyChart, speech or face models: tests used stand-ins.

**Figures I couldn't confirm from a maker's document:** the SC09 servo's shaft position and spline, the ESP32 board's exact size, your monitor's exact size (brands differ by a centimeter),
and whether the servo adapter runs from 5 V. Buy and measure these before you print. The servo commands match a published copy of the maker's library, but haven't moved a servo.

**Get these checked by someone qualified:**

- A **pharmacist or doctor**: the medicine table, the questions and all health wording.
- An **electrician or electronics engineer**: power, fuses and heat inside the box. Medicines share it with a PC and a screen, and the dispenser locks above 30 °C.
- Someone who knows **structures**: the wall mount, on your real wall.
- If it's ever for anyone outside your home, a **medical device lawyer** first. Selling it, lending it or using it at work or in a clinic can bring in FDA, pharmacy and privacy rules.

**Sharing the thermometer:** clean it before and after each use, with soap and lukewarm water or rubbing alcohol. One each is better, at about $6. Use it only in the mouth, and wait 30 minutes after food or drink.
Its button cell is dangerous if swallowed, so check that the battery door is tight.

**With kids around:** the tubes are **not** child-resistant. Use child-resistant sealed unit-dose packets, with their label on. No child-resistant packets, no medicine: never load loose tablets.
Keep medicine locked up somewhere else until every check in Build it has passed, and refit the two screws at the door's bottom edge after each refill. Once it's built, try hard to reach the wheels through the hatch (fingers, a bent wire, a child-sized probe), with the
power on and off. Only the key holder should know where the key is.

**Try one lane first.** Print one lane, wheel, tube and the hatch, and run 200 empty drops before you print the rest.

## Sources

- Taking a temperature by mouth: https://www.mayoclinic.org/how-to-take-temperature/art-20482578
- Drug Facts labels on DailyMed: https://dailymed.nlm.nih.gov/dailymed/drugInfo.cfm?setid= followed by
  `afa87bb5-7fcb-4ccd-acac-f7931242181f` (ibuprofen), `1622f694-4d63-4c56-8737-fae31f0ecfb7` (acetaminophen), `02941928-128a-2c88-e063-6294a90ac6ba` (naproxen),
  `0face45c-af24-3559-e063-6294a90abde5` (cetirizine), `0f343092-4fc7-1fff-e063-6294a90aba6e` (famotidine), `036ef1ed-32ef-46b8-8817-b3f63a014280` (calcium carbonate),
  `01da76d0-1979-4c45-9d39-c72ae4e4ffe2` (loperamide), `087a3a0b-8d3f-45ed-8807-0af47b446cac` (guaifenesin)
- Servo: https://www.waveshare.com/sc09-servo.htm · adapter: https://www.waveshare.com/bus-servo-adapter-a.htm · power switch: https://www.pololu.com/product/2810
- Adafruit: https://www.adafruit.com/product/5312 · /5188 · /2167 · /158 · /4090
- Epic patient apps: https://fhir.epic.com · Claude API: https://platform.claude.com/docs

## About this copy

The claude.ai design link above is private to the owner. The same design is in `3d-builds/` as plain text (Partdown), and in `wall-health-kiosk.step` for any CAD program.

## Licence

No licence has been chosen yet. You can view this, but copying or reusing it needs the owner's permission.
