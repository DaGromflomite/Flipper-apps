# WiFi Beacon Spam

A Flipper Zero app by **DaGromflomite** that builds named lists of WiFi network
names (SSIDs) on the Flipper and broadcasts them as fake beacon frames using a
**WiFi dev board running [ESP32 Marauder](https://github.com/justcallmekoko/ESP32Marauder)
firmware**, driven over the GPIO UART.

Built and tested against **Momentum firmware (API 87.1)**.

> ⚠️ **Legal:** beacon spam fills the air with fake access-point names. Only use
> it on networks / radio space you own or have written permission to test.
> You are responsible for how you use it.

---

## What it needs

- A Flipper Zero on **Momentum** firmware (API 87.1).
- A WiFi dev board (official ESP32-S2 WiFi Devboard or similar) flashed with
  **ESP32 Marauder** firmware, seated on the GPIO header.
- That's it — the app talks to the board over the same UART the Marauder
  companion uses (`momentum_settings.uart_esp_channel`, 230400 baud). It does
  **not** need the board for building/saving lists, only for transmitting.

## How it works

The app keeps one **queued list** (shown in the top bar as `Queued: <name> (N)`),
which is what **Transmit** broadcasts. The main menu:

| Item | What it does |
|------|--------------|
| **Make a List** | Starts a fresh list. Type an SSID → save, then you get **Add another SSID / Save List (name it) / Discard**. Keep adding (up to 64), then **Save List** and give it a name. The saved list becomes the queued list. |
| **Pick List** | File browser of your saved lists — choose one to load & queue. |
| **Transmit** | Broadcasts the queued list (`ssid -a -n "..."` for each name, then `attack -t beacon -l`). |
| **Stop Transmitting** | Stops the broadcast (`stopscan`). |
| **View / Edit List** | Scroll the queued list; tap a name to delete it (Right = Delete, Left = Cancel). |
| **Delete Saved List** | File browser → pick a saved list → confirm → removes that `.txt` from the SD. |
| **Spam 20 Random** | Quick test: 20 random SSIDs, no list needed. |
| **About** | Credits + the text-file format below. |

### Make a list without typing (drop a text file)

Saved lists are plain text files on the SD card in:

```
apps_data/beacon_spam/lists/
```

Create a `.txt` there with **one SSID per line**, e.g. `coffeeshops.txt`:

```
Free Airport WiFi
FBI Surveillance Van
Pretty Fly for a WiFi
Starbucks Guest
```

Rules: one name per line, **max 32 characters** per name, up to **64 names**.
Then open the app → **Pick List** → choose your file.

The working/queued list also auto-saves to `apps_data/beacon_spam/current.txt`
so it survives closing the app.

## Install (prebuilt)

Copy `release/beacon_spam.fap` to your SD card at:

```
/ext/apps/GPIO/beacon_spam.fap
```

It appears on the Flipper under **Apps → GPIO → WiFi Beacon Spam**.

## Build from source

Standard [`ufbt`](https://github.com/flipperdevices/flipperzero-ufbt) project:

```bash
cd beacon-spam
ufbt            # build -> dist/beacon_spam.fap
ufbt launch     # build + install + run on a connected Flipper
```

Built against the Momentum dev SDK (API 87.1). The icon is a 10×10 pixel
gromflomite head.

## Marauder commands used

`stopscan`, `clearlist -s`, `ssid -a -n "<name>"`, `ssid -a -r -g 20`,
`attack -t beacon -l`.

## License

GPLv3. Built with the help of Claude; design, testing and the DaGromflomite
artwork are the author's.
