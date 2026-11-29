# XRemote Plus

A modified version of **XRemote** — the advanced infrared remote app for Flipper Zero by
Sandro Kalatozishvili (@kala13x) — that adds one-click access to the remotes you actually use,
so you don't have to scroll through a huge IR library every time.

> **📖 New here? Read the [How to Use guide](docs/USAGE.md)** — layout, every page's buttons, Favorites, Custom/Edit, settings and troubleshooting.
>
> **Can't find Saved or Settings?** The app opens straight into your last remote. Press **Back twice** to reach the main menu.

## ☕ Support

Like the app? You can support development here: **[buymeacoffee.com/dagromflomite](https://buymeacoffee.com/dagromflomite)** 🙏

## What's new

| Feature | Where | What it does |
|---|---|---|
| **Last Remote** | Main menu (top) | Reopens the last remote you used, straight on the page you last had open (General, Control, Navigation, Playback or Custom). |
| **Auto-Open Last** | Settings | **On** (default): launching the app drops you right into your last remote, ready to use. **Off**: normal main menu. |
| **Favorites** | Main menu | **+ Add Remote** opens the file browser; the picked `.ir` file is saved to your favorites list. Selecting a favorite opens that remote immediately. |
| **Add to Favorites / Remove Favorite** | Bottom of every remote's page list | Toggle the current remote in or out of Favorites. The Favorites list updates immediately. |
| Browser starts at last remote | Saved / + Add Remote | The file browser opens at the folder of the last remote instead of the top of `/ext/infrared`. |

Everything else (layouts, Learn, Analyzer, Edit, custom buttons, alt names) is unchanged from the original.

### Saved data

Stored in `/ext/apps_data/xremote_plus/`. If you used the original XRemote before, your
settings (and any XRemote Plus pre-release favorites) are copied over automatically on first launch.


- `favorites.txt` — one remote path per line (max 64).
- `last_remote.cfg` — last remote path + last page.
- `xremote.cfg` — original settings plus the new `openLast` key (older config files load fine; the key defaults to On).

## Install (no compiling needed)

Download the `.fap` for your firmware from the [latest release](https://github.com/DaGromflomite/flipper-xremote-plus/releases/latest):

| Your firmware | Download |
|---|---|
| Momentum (release, e.g. mntm-012) | `xremote_plus-momentum.fap` |
| Momentum (dev) | `xremote_plus-momentum-dev.fap` |
| Unleashed (release, e.g. unlshd-095) | `xremote_plus-unleashed.fap` |
| Unleashed (dev) | `xremote_plus-unleashed-dev.fap` |
| Official (release, e.g. 1.5.1) | `xremote_plus-official.fap` |
| Official (dev) | `xremote_plus-official-dev.fap` |

1. Copy the file to `/ext/apps/Infrared/` on the Flipper's SD card (qFlipper, the Flipper mobile
   app, or an SD card reader). The file name doesn't matter.
2. Open **Apps → Infrared → XRemote Plus**.

It installs next to the stock XRemote (different app ID), so you can keep or delete the original.
If the Flipper says the app is outdated / API mismatch, grab the build for your firmware's
channel (release vs dev), or build it yourself:

```sh
pip install ufbt
ufbt update --index-url=<your firmware's SDK index>   # Momentum / Unleashed / official
ufbt                                                  # output: dist/xremote_plus.fap
```

## Tested

On real hardware (Flipper Zero, Momentum mntm-012): first launch with and without old XRemote data, main menu, adding favorites through the
browser, opening a favorite, closing and relaunching (opens straight into the last remote's last
page), the Last Remote button, removing a favorite from inside a remote (list refreshes), and the
Auto-Open Last setting on and off. `tools/flipper_rpc.py` is the small RPC script used to take
screenshots and press buttons from a PC during testing.

## Credits and license

- Original app: **XRemote** © 2023 Sandro Kalatozishvili (@kala13x), GPLv3. The original repository
  (`github.com/kala13x/flipper-xremote`) is no longer online; this version is based on the copy
  distributed in xMasterX's `all-the-plugins` collection (fap_version 1.4).
- XRemote Plus changes © 2026 DaGromflomite, also released under **GNU GPLv3** (see `LICENSE`).
  Modified files carry a "Modified 2026-11-28" notice in their header; `xremote_favorites.c/.h`
  are new.
- The feature idea, requirements, and hardware testing were done by DaGromflomite; the code changes
  were written with the help of Claude (Anthropic's AI assistant).

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
see the GNU General Public License for details.
