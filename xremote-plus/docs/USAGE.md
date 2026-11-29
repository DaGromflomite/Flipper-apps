# XRemote Plus: How to Use

XRemote Plus turns any saved infrared remote (`.ir` file) into a real remote on your Flipper Zero:
the Flipper's d-pad becomes Power, Volume, Channel, arrows, Play/Pause and more, instead of a long
list of buttons you have to scroll through.

---

## 1. Quick start (first time)

1. Open **Apps → Infrared → XRemote Plus**.
2. Choose **Saved**, browse to your TV's `.ir` file and press **OK**.
3. Pick a page (**General**, **Control**, …) and start pressing buttons. Point the Flipper's top edge
   (the IR window) at the TV.
4. Optional: press **Back** once to get to the page list, scroll to the bottom and choose
   **Add to Favorites**.

From now on, opening XRemote Plus takes you **straight back into that remote**, on the page you used
last. No menus, no scrolling.

---

## 2. How the app is laid out

```
 Launch XRemote Plus
        │
        │  (Auto-Open Last = On, which is the default)
        ▼
 ┌──────────────────────┐   Back   ┌──────────────────────┐   Back   ┌──────────────────────┐
 │  REMOTE PAGE         │ ───────► │  PAGE LIST           │ ───────► │  MAIN MENU           │
 │  e.g. Control:       │          │  General             │          │  Last Remote         │
 │  ▲ Ch+   ▼ Ch-      │ ◄─────── │  Control             │          │  Favorites           │
 │  ◄ Vol-  ► Vol+     │    OK    │  Navigation          │          │  Learn               │
 │  OK Play/Pause       │          │  Playback            │          │  Saved               │
 └──────────────────────┘          │  Custom              │          │  Analyzer            │
                                   │  Edit                │          │  Settings            │
                                   │  Add to / Remove     │          │  About               │
                                   │     Favorite         │          └──────────────────────┘
                                   └──────────────────────┘                  │ Back
                                                                             ▼
                                                                        App closes
```

**Remember:** if you opened straight into a remote, **press Back twice** to reach the main menu
(Saved, Favorites, Settings, …).

The main menu shows four lines at a time. Press **Down** to see the rest (Saved is the 4th item,
Settings the 6th).

---

## 3. Main menu

| Item | What it does |
|---|---|
| **Last Remote** | Opens the remote you used last, on the page you used last. If you haven't used one yet, it opens the file browser. |
| **Favorites** | Your shortlist of remotes. Select one to open it instantly. **+ Add Remote** (top of the list) opens the file browser and saves the file you pick. |
| **Learn** | Record buttons from a physical remote (same as the original XRemote). |
| **Saved** | Browse all your `.ir` files (`/ext/infrared` and subfolders) and open one. The browser starts in the folder of your last remote. |
| **Analyzer** | Shows the details of IR signals the Flipper receives. |
| **Settings** | See [Settings](#6-settings). |
| **About** | Version info. |

---

## 4. The remote pages

Each page maps the d-pad to a set of common buttons. XRemote Plus finds them **by name** in your
`.ir` file. If your file calls them something else (e.g. `VOL+` instead of `Vol_up`), the
**Alt Names** setting matches the common alternatives automatically.
A button that doesn't exist in your file simply does nothing.

| Page | OK | Up | Down | Left | Right | Hold Back* |
|---|---|---|---|---|---|---|
| **General** | Power | Input | Setup | Menu | List | Back |
| **Control** | Play/Pause | Channel + | Channel − | Volume − | Volume + | Mute |
| **Navigation** | OK | Up | Down | Left | Right | Back |
| **Playback** | Pause | Next | Previous | Rewind | Fast forward | Play |
| **Custom** | *you choose* | *you choose* | *you choose* | *you choose* | *you choose* | Back |

\* With the default **Exit Apps = Press** setting: a **short Back** leaves the page, and **holding
Back** sends the button in the last column. Set **Exit Apps = Hold** to swap that (short Back sends
the button, hold Back leaves).

**Tip for TVs:** **Control** is the everyday page (volume, channels, play/pause). Open it once and
XRemote Plus will open there every time.

### Custom page and Edit: any button you want

The fixed pages only cover standard buttons. To reach anything else (Netflix, Sleep, Subtitles,
number keys, …):

1. From the page list, choose **Edit**.
2. Assign any button from your `.ir` file to each key: **Ok / Up / Down / Left / Right**, each with a
   **press** and a **hold** action (10 buttons total).
3. Go back and open **Custom**. Your keys now send those buttons.

The layout is saved inside that remote's `.ir` file, so each remote can have its own Custom page.

---

## 5. Favorites

- **Add from the menu:** Main menu → **Favorites** → **+ Add Remote** → pick the file.
- **Add from inside a remote:** page list → bottom item **Add to Favorites**.
- **Remove:** open the remote → page list → **Remove Favorite**. The Favorites list updates right away.
- Up to 64 favorites. They're shown by file name (e.g. `Samsung.ir` shows as **Samsung**), so
  renaming your files (`Living_Room_TV.ir`) makes the list easier to read.

---

## 6. Settings

| Setting | Options | What it does |
|---|---|---|
| **Orientation** | Horizontal / Vertical | Screen rotation for the remote pages. |
| **IR Msg Repeat** | 1–127 | How many times each signal is sent per press. Raise it if your TV misses presses; lower it if a press counts twice. Default 2. |
| **Exit Apps** | Press / Hold | How **Back** behaves on remote pages (see the table above). |
| **Alt Names** | On / Off | Match common alternative button names (`VOL+`, `ch_up`, `source`, …). The list lives in `/ext/apps_data/xremote_plus/alt_names.txt` and you can edit it. |
| **Auto-Open Last** | On / Off | **On:** the app opens straight into your last remote. **Off:** it opens on the main menu. |

---

## 7. Troubleshooting

| Problem | Fix |
|---|---|
| I can't find **Saved** / Settings | You're inside a remote. Press **Back twice** to reach the main menu, then scroll **Down**. |
| A button does nothing | That button isn't in the `.ir` file under a recognised name. Use **Edit → Custom** to map it directly. |
| TV misses presses | Settings → **IR Msg Repeat** higher (3–5), and aim the Flipper's top edge at the TV. |
| One press changes volume/channel twice | Settings → **IR Msg Repeat** lower (1). |
| I want the normal menu on launch | Settings → **Auto-Open Last → Off**. |
| "Outdated app" / API mismatch | You downloaded the build for the wrong firmware. Get the matching `.fap` from the [releases page](https://github.com/DaGromflomite/flipper-xremote-plus/releases/latest). |

---

## 8. Where things are saved

`/ext/apps_data/xremote_plus/`

| File | Contents |
|---|---|
| `favorites.txt` | One remote path per line. |
| `last_remote.cfg` | Last remote + last page. |
| `xremote.cfg` | Settings. |
| `alt_names.txt` | Alternative button names (editable). |

Coming from the original XRemote? Your settings are copied over automatically the first time
XRemote Plus starts.
