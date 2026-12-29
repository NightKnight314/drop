# Drop

A desktop pet: a drop of living slime that falls to the bottom of your screen. Written in Blood, for macOS, Windows and Linux.

Tap it, drag it, fling it. Hold it against the left, right or top edge to stick it there, and pull it off to free it. Right-click it for the menu: the Pomodoro timer, Settings and Quit. Settings are remembered.

## Install

You build Drop yourself with [Blood](https://github.com/anomalyco/blood). The result is a single file that you can keep anywhere.

### macOS

Needs macOS 15 or later on Apple Silicon. The Liquid Glass behind the drop needs macOS 26; without it the drop is only translucent.

```sh
xcode-select --install    # Apple's compiler, if you don't have it
curl -fsSL https://blood-lang.org/install.sh | sh
export PATH="$HOME/.blood/bin:$PATH"

git clone https://github.com/NightKnight314/drop.git && cd drop
blood build drop.main -o build/drop
./build/drop
```

### Windows

Needs 64-bit Windows 10 or 11 and a graphics driver with OpenGL 3.3. Blood's support for Windows is still experimental.

In PowerShell, install Git, Clang and Microsoft's C++ tools:

```powershell
winget install Git.Git LLVM.LLVM
winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
Invoke-WebRequest https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.ps1 -OutFile install.ps1
powershell -ExecutionPolicy Bypass -File install.ps1
```

Then open a new PowerShell window, so it finds them:

```powershell
git clone https://github.com/NightKnight314/drop.git; cd drop
blood build drop.main -o build/drop.exe
.\build\drop.exe
```

### Linux

Needs a graphics driver with OpenGL 3.3, and X11, or Wayland with XWayland (most desktops have it). On Ubuntu 24.04 or Debian 13:

```sh
sudo apt install git curl clang lld libgtk-3-dev libasound2-dev libegl-dev
curl -fsSL https://blood-lang.org/install.sh | sh
export PATH="$HOME/.blood/bin:$PATH"

git clone https://github.com/NightKnight314/drop.git && cd drop
blood build drop.main -o build/drop
./build/drop
```

- On Wayland, the drop's eyes only follow the pointer while it is over the drop or another X11 window.
- Fedora and other systems that keep glib's headers in `/usr/lib64` can't build it yet, because Blood refuses that folder.

### Good to know

- To use `blood` in later terminals on macOS or Linux, add the `export PATH` line to `~/.zshrc` or `~/.bashrc`.
- If the program stops at once on an older Intel or AMD computer, build it with the environment variable `BLOOD_CPU` set to `x86-64`.
- To update, run `git pull` in the `drop` folder and build again.
- To remove it, quit Drop from its menu and delete the folder. Settings are kept in the `drop.pet` preferences on macOS (`defaults delete drop.pet`), under `HKEY_CURRENT_USER\Software\Drop` on Windows, and in `~/.config/drop` on Linux.
- To skip building on Windows or 64-bit Intel or AMD Linux, sign in to GitHub, open the newest finished run under [Actions](https://github.com/NightKnight314/drop/actions/workflows/build.yml?query=branch%3Amain+is%3Asuccess) and download the program from the bottom of the page. It is not signed, so Windows may warn you: choose More info, then Run anyway. On Linux it needs GTK 3, and `chmod +x drop` before it will start.

## The code

- `fluid.blood`: the particle fluid (SPH) and the self-gravity that holds it together
- `pet.blood`: the face, moods, sticking to walls, and answers to the pointer
- `timer.blood`: the Pomodoro clock
- `coach.blood`: how the blob acts out the Pomodoro, what it says, and the menu's rows
- `sound.blood`: the synthesizer that turns the liquid's motion into splashes
- `knobs.blood`: every setting, with its page, range, default and tooltip
- `look.blood`: what the shader and the glass are told each frame
- `main.blood`: pointer, menu and settings to blob to window and speakers
- `host/`: each system's window, menu, settings, speech bubble and audio output
  - `pet_mac.m`, the `*_mac.h` files and `drop.metal`: macOS, with Liquid Glass and Metal
  - `pet_win.c`: Windows
  - `pet_linux.c`: Linux, with GTK 3 and ALSA
  - `drop_gl.h`, `drop_glsl.h`, `bubble.h` and `shared.h`: what Windows and Linux share
- `tools/film.blood`: renders a scripted scene to a PNG, to check the look: `blood run drop.film.main -- sheet.png`
- `tools/tape.blood`: records a scripted scene's sound to a WAV: `blood run drop.tape.main -- scene.wav`
