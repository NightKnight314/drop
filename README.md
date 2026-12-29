# Drop

A desktop pet: a drop of living slime that falls to the bottom of your screen. Written in Blood, for macOS on Apple Silicon. The Liquid Glass behind it needs macOS 26; without it the drop is only translucent.

    blood build drop.main -o build/drop && ./build/drop

Tap it, drag it, fling it. Hold it against the left, right or top edge to stick it there, and pull it off to free it. Right-click it for the menu: the Pomodoro timer, Settings and Quit. Settings are remembered.

- `fluid.blood`: the particle fluid (SPH) and the self-gravity that holds it together
- `pet.blood`: the face, moods, sticking to walls, and answers to the pointer
- `timer.blood`: the Pomodoro clock
- `coach.blood`: how the blob acts out the Pomodoro, what it says, and the menu's rows
- `sound.blood`: the synthesizer that turns the liquid's motion into splashes and squelches
- `knobs.blood`: every setting, with its page, range, default and tooltip
- `look.blood`: what the shader and the glass are told each frame
- `main.blood`: pointer, menu and settings to blob to window and speakers
- `host/`: the macOS window, menu, settings, speech bubble, audio output, Liquid Glass and Metal shader
- `tools/film.blood`: renders a scripted scene to a PNG, to check the look: `blood run drop.film.main -- sheet.png`
- `tools/tape.blood`: records a scripted scene's sound to a WAV: `blood run drop.tape.main -- scene.wav`
