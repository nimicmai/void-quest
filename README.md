# void

beat saber mod for quest. hides the environment so you play in empty black space. notes, walls, sabers and hud stay.

it also loads custom platforms converted from pc.

made for beat saber 1.40.8 on quest.

## install

download `void.qmod` from [releases](../../releases) and add it in modsbeforefriday with upload files.

settings are in mod settings, the void button in the main menu, and the void tab at song select.

## settings

- **void**: on/off
- **hide song / menu environment**
- **distance fog**: notes fade in from the dark instead of popping in
- **pulse**: the void glows a little on big light flashes
- **platform**: pick a converted platform, loads next song
- **platform light brightness**
- **platform triangle limit**: big platforms get trimmed to fit
- **competitive / show**: presets

## platforms

pc platforms (`.plat`) have to be converted first.

on windows, unzip `void-converter.zip` and drag `.plat` files onto `convert platforms.bat`. first run sets itself up, you just need python 3 installed. then upload the `.qplat` files with modsbeforefriday and restart the game.
now we also have linux <3

on linux (or mac), run `./convert-platforms.sh file.plat ...`, or with no arguments to convert every `.plat` next to it. same deal, needs python 3.

or run it yourself:

```
pip install UnityPy numpy pyfqmr scipy
python plat2qplat.py input.plat [output.qplat] [--budget 100000] [--max-texture 512]
```

works: meshes, textures, tube lights, track rings, the default floor and highway if the platform keeps them.

not yet: particles, animations, skyboxes, spectrograms, custom shader effects.

only share converted platforms if the original creator is cool with it.

## building

needs qpm, android ndk r27c, cmake and ninja.

```
qpm restore
cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_ANDROID_NDK=<ndk> -B build
cmake --build build
qpm qmod zip
```

## credits

environment hiding started from narze's [passthrough mod](https://github.com/narze/beatsaber-quest-passthrough-mod).
