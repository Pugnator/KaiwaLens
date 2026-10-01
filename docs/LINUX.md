# KaiwaLens on Linux

What runs where, how to install it, what each desktop allows, and what to
send with a bug report. Spec 026 built the port; spec 032 finished its
services. The test book for checking it by hand is
[testbooks/linux-ubuntu-2604.md](testbooks/linux-ubuntu-2604.md).

## Where it runs

| Release | Support |
|---|---|
| Ubuntu 26.04 LTS | Supported: the package is built and tested on it |
| Ubuntu 24.04 LTS | Best effort |
| Other distributions | Best effort; the `.deb` is for Debian and Ubuntu |

| Session | What happens |
|---|---|
| GNOME on Wayland (Ubuntu's default) | Runs through XWayland. Screen reading and the shortcuts go through the desktop's portals, which ask once. |
| X11 (for example Xfce) | Runs directly: the screen is read and the shortcuts are bound without asking. |
| Wayland without XWayland | Does not start, and says why: KaiwaLens needs XWayland to put its windows over other programs. Turn XWayland on, or install the `xwayland` package, then log in again. |

## Installing

Download `kaiwalens_<version>_amd64.deb` from kaiwalens.org and install it
with the package manager, which brings in what it depends on:

```sh
sudo apt install ./kaiwalens_<version>_amd64.deb
```

**New versions** come from kaiwalens.org the same way. KaiwaLens does not
check for updates on Linux, and its tray menu says where new versions are
(spec 032: no update route for now). A signed APT repository is proposed in
[LINUX-PACKAGING-PLAN.md](LINUX-PACKAGING-PLAN.md) and is the owner's decision.

**Removing** it with `sudo apt remove kaiwalens` keeps your settings and
dictionaries, as Debian expects.

**Where your files are:**

| What | Where |
|---|---|
| Settings | `~/.config/KaiwaLens` |
| Dictionaries and your words | `~/.local/share/KaiwaLens` |
| The log | `~/.local/state/KaiwaLens` |

Nothing is written under `/usr`.

## What each desktop allows

| Area | What to expect | Why |
|---|---|---|
| Reading the screen on Wayland | The desktop asks once whether KaiwaLens may share the screen, and shows its sharing indicator while it does. If you refuse, KaiwaLens says so and does not ask again until you capture or start Watch yourself. If you stop sharing from the indicator, Watch says so. | The ScreenCast portal is how a Wayland program may see the screen. |
| Shortcuts on GNOME 48 and later | The desktop asks once to bind them. | The GlobalShortcuts portal. |
| Shortcuts on GNOME before 48 | KaiwaLens says it cannot get a shortcut there. Bind `kaiwalens --capture` in the desktop's keyboard settings instead, or capture from the tray menu. | No GlobalShortcuts portal. XWayland's key grabs work only while a KaiwaLens window has focus. |
| The tray icon on GNOME | Needs the AppIndicator extension (Ubuntu ships it). Without a tray, KaiwaLens opens its menu as a window. | GNOME has no tray of its own. |
| Copying text to look it up | Works on X11 and for programs that run through XWayland. A copy in a native Wayland program reaches KaiwaLens when the desktop passes it on; KDE does that only for the focused program. | X11's clipboard is read through XFixes; Wayland's is the compositor's. |
| Locking the screen | Watch pauses while the screen is locked and looks again when you unlock. | logind's lock signals. A system without systemd's logind does not report the lock, and Watch keeps its own pace. |

## Japanese voices

"Hear it" on a word card speaks through speech-dispatcher with a Japanese
voice. Without one, the card says what to install.

| Release | Install |
|---|---|
| Ubuntu 26.04 | `sudo apt install speech-dispatcher-openjtalk open-jtalk open-jtalk-mecab-naist-jdic hts-voice-nitech-jp-atr503-m001` |
| Ubuntu 24.04 | `sudo apt install open-jtalk open-jtalk-mecab-naist-jdic hts-voice-nitech-jp-atr503-m001` (the Open JTalk module is part of speech-dispatcher there) |
| Other distributions | Install speech-dispatcher and an Open JTalk voice for it from your distribution, or build Open JTalk and its speech-dispatcher module from source. |

Without speech-dispatcher at all, install it first (`sudo apt install
speech-dispatcher`; the `.deb` recommends it). Restart KaiwaLens after
installing a voice.

## Reporting a problem

Run this first and attach its output. It names the session, the desktop,
XWayland's version, the portals and their versions, the tray, the screens,
the speech engine and its Japanese voices, every service's state, and where
the files are:

```sh
kaiwalens --log-session
```

Then the log, `~/.local/state/KaiwaLens/log.txt`.
