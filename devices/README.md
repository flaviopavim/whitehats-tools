# WhiteHats Devices

Controls ESP32 boards, ESP8266 boards, computers and other devices over the internet, through the [WhiteHats device API](https://whitehats.com.br/api). It needs a WhiteHats account. Commands travel through the server, so you do not need to open ports on your router.

```
WhiteHats Devices  ──► whitehats.com.br (queue) ◄── board asks every few seconds
```

## What it does

- **My devices**: every device of your account, whether it is online, and its readings. Turn outputs on and off, pulse them, send any command and see the answers.
- **New board**: writes the Arduino sketch of an ESP32 or ESP8266 with your Wi-Fi, the outputs you list, an API key made for that board and the root certificate of the server.
- **Account**: sign in with e-mail and password (with the e-mail code, if two-step verification is on) or with an API key.

## Add a board

1. Sign in.
2. Open **New board**, give it a name, type the Wi-Fi and list the outputs, one per line: `name pin [low] [pwm]`.
3. **Create a key**, **Get from the server** (certificate), **Save sketch**.
4. In the Arduino IDE, install the `esp32` or `esp8266` board package and the ArduinoJson 7 library, open the sketch and upload it.
5. The board appears in **My devices** the first time it connects.

## Commands of the sketch

| Command | Effect |
|---|---|
| `fan on`, `fan off`, `fan toggle` | Any output, by its name |
| `light 01 on`, `relay 1 off` | Outputs named `light01`, `relay1` |
| `door open`, `door close` | Output named `door` (a short pulse) |
| `pulse fan 500` | On for 500 ms |
| `pwm led 128` | Outputs marked `pwm` |
| `status`, `reboot` | State of the board, restart |
| `custom …` | Your own code, in `onCustomCommand()` |

Put your sensor readings in `onReport()`: they appear under the outputs.

The server does not interpret commands. Any other device or program that follows the API can be controlled too: type its command in **Command**.

## Security

- The password is never stored. Only the session token is kept, encrypted by Windows for your user (DPAPI).
- Only HTTPS servers are accepted.
- `secrets.h` holds your Wi-Fi password and the key of the board. Never publish it (this repository ignores it).
- The key created for a board has the `devices` permission only and works only under its name. If a board is lost, revoke its key on the site.
- A relay can move gates, doors and mains voltage. Only control what is yours, and do not rely on it where a lost connection could hurt someone.

## Files

| File | Content |
|---|---|
| `src/api.h` | API client, commands, sketch settings and saved session (tested in `tests/selftest.cpp`) |
| `src/gui.cpp` | The window |
| `firmware/WhiteHatsDevice/` | Sketch for ESP32 and ESP8266, and `secrets.example.h` to fill in by hand |
