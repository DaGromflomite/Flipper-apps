# Flipper apps

A collection of [Flipper Zero](https://flipperzero.one/) applications by **DaGromflomite**.
Built and tested against Momentum firmware (API 87.1). All apps are GPLv3.

| App | What it does |
|-----|--------------|
| [**quac**](./quac) | Quac! (Quick Action) remote, extended with an **XRemote-style on-screen IR remote**: save a whole `.ir` file (e.g. `LG_C1`) as one renamable item that opens as a navigable button remote, with a smart default button order, in-app button reordering (saved per remote), and folder item Move Up/Down. |
| [**xremote-plus**](./xremote-plus) | XRemote for Flipper Zero + Last Remote, Favorites and Auto-Open Last. |

## ☕ Support

If these apps are useful to you, you can support development here: **[buymeacoffee.com/dagromflomite](https://buymeacoffee.com/dagromflomite)** 🙏

## Building

Each app is a standard `ufbt` project. From inside an app's folder:

```bash
ufbt            # build -> dist/<app>.fap
ufbt launch     # build + install + run on a connected Flipper
```

Prebuilt `.fap` binaries are included in each app's `release/` or `dist/` folder where available, so you can copy them straight to `/ext/apps/...` on your SD card without building.

## Credits & licensing

Everything here is **GPLv3**.

- **quac** is a fork of [rdefeo/quac](https://github.com/rdefeo/quac) (Quick Action remote, GPLv3). Its on-screen IR remote view ports the button/icon drawing from **[kala13x/flipper-xremote](https://github.com/kala13x/flipper-xremote)** (XRemote, GPLv3, © 2023 Sandro Kalatozishvili) so the remote matches XRemote's look while staying self-contained (no runtime dependency on XRemote).
- **xremote-plus** is based on [kala13x/flipper-xremote](https://github.com/kala13x/flipper-xremote) (GPLv3).

Original authors retain their copyrights; changes in this repository are made under the same GPLv3 license. Parts of this work were developed with assistance from Claude (Anthropic); design, testing and direction by DaGromflomite.
