> **Note:** This project is no longer actively developed. The code and releases stay available.

# Take Check

You record for an hour, stop, and find out that the microphone was muted. Take Check is a panel for OBS Studio that notices such things while you record, and tells you at the end whether the take can be used.

![The panel after a take: the microphone as a wave, the picture as stripes of its colors, and red frames around what went wrong](docs/look.png)

[![CI](https://github.com/z00mggwp/takecheck/actions/workflows/ci.yml/badge.svg)](https://github.com/z00mggwp/takecheck/actions/workflows/ci.yml)

## What it notices

| | When |
| --- | --- |
| **You talk while muted** | after about two seconds. The slider at zero and a source that is in no audio track count as muted too |
| **A microphone records nothing** | after 30 seconds, you can change that |
| **The game or desktop is silent** | after 2 minutes |
| **The sound is distorted** | when it stays at the limit |
| **The picture is black** | after 4 seconds, as when a game capture fails |
| **The picture stands still** | after a minute |
| **Frames get lost** | more than 1 of 50 within 10 seconds |
| **The disk gets full** | when less than 10 minutes fit |

It tells you with a notification of your system, so you see it in a game as well. Everything stays on your computer, and nothing is written into your video.

After the take, **Copy the list** puts the times on the clipboard. They are the times of the file, also when you paused the recording.

## Install

Close OBS first. Download the file from the [latest release](https://github.com/z00mggwp/takecheck/releases/latest).

**Windows.** Unpack `takecheck-windows.zip` into `C:\ProgramData\obs-studio\plugins`. Create the folder if it is not there. The result has to be `C:\ProgramData\obs-studio\plugins\takecheck\bin\64bit\takecheck.dll`.

**Linux.** Unpack `takecheck-linux.tar.gz` into `~/.config/obs-studio/plugins`.

Start OBS and choose **Docks → Take Check**. OBS 31 or newer is needed.

There is no build for macOS yet.

## What has been tested

![The panel inside OBS 32 during such a test](docs/obs.png)

The rules and the panel have tests of their own. On Linux, every change also records with the real OBS: with a sound that stops and a black picture, both have to be found at the right time. On Windows, OBS 33 records a black picture, which has to be found. That computer has no microphone, so the sound is only tested on Linux. If something is odd, please [open an issue](https://github.com/z00mggwp/takecheck/issues) with the log of OBS.

## Build it

See [CONTRIBUTING.md](CONTRIBUTING.md).

GPL-2.0-or-later, as OBS itself, see [LICENSE](LICENSE).
