# Real-Time Clock for Majora's Mask: Recompiled

Termina runs on your PC's clock. In-game time is the actual local time, one day lasts 24 real hours, and the three-day cycle takes 72.

## Install

Requires [Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp) 1.2.2 or newer, on Windows or Linux (x64).

1. Download `mm_real_time_clock.zip` from the [latest release](https://github.com/SeraphinEveles/Majora-s-Mask-Real-Time-Clock/releases/latest).
2. Start Zelda 64: Recompiled and drag the zip onto its window.
3. Enable Real-Time Clock in the Mods menu before starting the game.

To install by hand, put `mm_real_time_clock.nrm` and `realtime_native.dll` (`realtime_native.so` on Linux) together in the `mods` folder. On Windows that is `%LOCALAPPDATA%\Zelda64Recompiled\mods`, or the game's own folder if it is set up as portable.

## Behavior

- Days change at 6 AM and keep passing while the game is closed. Save on Day 1 tonight, come back tomorrow evening, and it is the evening of Day 2.
- Resetting time (Song of Time or a moon crash) puts you on Day 1 at the current time of day. The title card still says "Dawn of the First Day". The cycle ends at the third 6 AM after that, so only a start at dawn gives the full 72 hours.
- Pausing, cutscenes and textboxes hold the clock. It catches up when play resumes.
- If the game falls behind by a day or more, it goes straight to the latest dawn, then to dusk if it is night.
- If the PC's clock is moved back, the day stays and the time of day follows.
- Inverted Song of Time has no effect.
- People walk at normal speed, so they reach their destinations early and wait there. Events that are driven directly by the clock take as long as the clock says: the ranch is under attack from 2:30 to 5:15 AM.

## Options

| Option | Values |
| --- | --- |
| Time Skips | **Off**: the clock always matches the PC and Song of Double Time does nothing. The scarecrow's dance to dawn and Grandma's long story still move on to the next day. **On**: those skips push the game ahead of the PC's clock until the cycle ends. |
| Moon While Away | **Waits**: if the third night ended while you were away, you return on the Final Day. **Falls**: the moon crashes, and you lose everything since the last Song of Time. |
| Digital Clock | **24-Hour**, 12-Hour or Off |

The start date of the cycle is kept in two unused fields of the save file. Removing the mod leaves the save usable.

## Known limits

- The title card of a new cycle always says "Dawn of the First Day", whatever the time.
- Cremia's wagon ride and the ranch defense have not been played through with the mod yet. Reports are welcome.

## Building

Needs clang and lld with MIPS support, make, a mingw-w64 compiler for the Windows library, and `RecompModTool` from [N64Recomp](https://github.com/N64Recomp/N64Recomp).

    git clone --recurse-submodules https://github.com/SeraphinEveles/Majora-s-Mask-Real-Time-Clock
    cd Majora-s-Mask-Real-Time-Clock
    make
    RecompModTool mod.toml build
    x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -e DllMainCRTStartup -o build/realtime_native.dll native/realtime_native.c -lkernel32
    gcc -O2 -shared -fPIC -fvisibility=hidden -o build/realtime_native.so native/realtime_native.c

`sh tests/run.sh` runs the mod against the original day/night code from the decompilation with a simulated clock. It needs python3 and gcc-multilib.

## AI disclosure

This mod was made with AI. The idea, direction and playtesting feedback are SeraphinEveles's. The code, tests and documentation were written by Claude, Anthropic's AI model, which also ran the automated tests in the simulator and in the game.

## License

MIT. Based on [MMRecompModTemplate](https://github.com/Zelda64Recomp/MMRecompModTemplate) (CC0). No game assets or ROM data are included.
