// Copy this file to "secrets.h" (same folder) and fill it in. NEVER publish secrets.h.
// WhiteHats Devices ("New board") writes it for you.
#pragma once

#define WIFI_SSID "your-network"
#define WIFI_PASS "your-wifi-password"

#define WH_HOST "whitehats.com.br"
#define WH_PORT 443
#define WH_DEVICE_LABEL "ESP32 Garage"   // the board appears under this name

// API key tied to this board (site: Devices > API keys, permission "devices"). Recommended.
#define WH_API_KEY ""
// Only if WH_API_KEY is empty: your login. Prefer an account used just for devices.
#define WH_EMAIL ""
#define WH_PASSWORD ""

// {name, pin, active low, pwm}
#define WH_OUTPUTS \
  {"light01", 2,  false, false, false}, \
  {"relay1",  21, true,  false, false}, \
  {"door",    23, true,  false, false},

// Root certificate of the server (PEM). Without it the connection is refused.
// WhiteHats Devices reads it for you; by hand: openssl s_client -showcerts -connect whitehats.com.br:443
static const char WH_ROOT_CA[] PROGMEM = R"PEM(
-----BEGIN CERTIFICATE-----
PASTE_THE_ROOT_CERTIFICATE_HERE
-----END CERTIFICATE-----
)PEM";
