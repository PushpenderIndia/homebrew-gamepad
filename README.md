# gamepad-wake

Makes the **Ant Esports GP300 Pro V2** wireless controller work on a Mac.

Some USB gamepad dongles connect to a Mac but never show up as a controller. `gamepad-wake` runs quietly in the background and switches the dongle on whenever you plug it in. macOS then uses its own built-in Xbox controller driver.

## Why this exists

The Ant Esports GP300 Pro V2 doesn't officially support Mac. Its box lists only PC, PS3 and Android, and we couldn't find a Mac driver for it. When we plugged one into a Mac, the dongle connected but macOS never recognised it as a controller. So we worked out where it was getting stuck and wrote this small helper to get it going.

## Install

You need [Homebrew](https://brew.sh). Paste this into Terminal:

```sh
brew install pushpenderindia/gamepad/gamepad-wake && brew services start gamepad-wake
```

Plug in the dongle and turn on the controller. The helper starts again by itself each time you log in.

## Tested on

| Controller | Dongle USB ID | Mac |
|---|---|---|
| Ant Esports GP300 Pro V2 (2.4 GHz dongle) | `24c6:542a`, maker "ShanWan" | Apple silicon, macOS 27.0.1 |

On this controller, the switch-on request moved the dongle to Xbox 360 mode, macOS listed it as a standard gamepad, and it worked in a browser game in Chrome. The background helper also switches it on by itself when the dongle is plugged in.

Other controllers with the same dongle ID may work too, but haven't been tested.

## If it doesn't work

1. Check that macOS sees the dongle:

   ```sh
   ioreg -rc IOUSBHostDevice -w0 -d1 | grep -E '"USB Product Name"|"idVendor"|"idProduct"'
   ```

   - **Nothing is listed:** no data is reaching the Mac, and software can't fix that. Push the dongle in firmly, try another USB-C adapter or hub that carries data, and check **System Settings → Privacy & Security** for USB accessories waiting for approval.
   - **`idVendor` 9414 and `idProduct` 21546:** the dongle is waiting to be switched on. Run `gamepad-wake --once`.
   - **`idVendor` 1118 and `idProduct` 654:** the dongle is on and in Xbox 360 mode. Press Home on the controller, then reload your game.
   - **Any other numbers:** this dongle isn't supported yet. Open an issue with the output.
2. Check that the helper is running with `brew services info gamepad-wake`, or read its log at `$(brew --prefix)/var/log/gamepad-wake.log`.

## How it works

The dongle tries several USB identities until the computer accepts one:

1. A generic "Wireless Gamepad" (`2563:0575`)
2. An Xbox One controller (`24c6:542a`)
3. An Xbox 360 controller (`045e:028e`)

macOS has no driver for the second identity, so nothing talks to the dongle, and it stays there. `gamepad-wake` does what a driver would do first: it selects configuration 1, then reads the greeting the dongle sends. The dongle then moves on to the third identity, which macOS supports.

It is a small C program that uses Apple's IOKit. It needs no kernel extension, administrator password or security changes, never writes to the dongle's firmware, and makes no network connections. It waits for a USB event instead of polling.

## Uninstall

```sh
brew services stop gamepad-wake && brew uninstall gamepad-wake && brew untap pushpenderindia/gamepad
```

## Build from source

```sh
make
./gamepad-wake --once
```

## License

[MIT](LICENSE). This is an unofficial project, not affiliated with Ant Esports, ShanWan, Microsoft or Apple.
