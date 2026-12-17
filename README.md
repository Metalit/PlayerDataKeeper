# PlayerDataKeeper

Preserves your player data (scores, controller offset, etc) between updates or any other time it might be lost

## Building

Use QPM2, CMake 3.25 or newer, Ninja and Python 3. Set `ANDROID_NDK_HOME` to NDK 30 or run `qpm2 ndk resolve -d` first.

```sh
qpm2 restore
qpm2 qmod zip
```

This builds `PlayerDataKeeper.qmod` for the Beat Saber version supplied by `bs-cordl`. Use `qpm2 s build` to build just the library.

## Credits

* [zoller27osu](https://github.com/zoller27osu), [Sc2ad](https://github.com/Sc2ad) and [jakibaki](https://github.com/jakibaki) - [beatsaber-hook](https://github.com/sc2ad/beatsaber-hook)
* [raftario](https://github.com/raftario)
* [Lauriethefish](https://github.com/Lauriethefish), [danrouse](https://github.com/danrouse) and [Bobby Shmurner](https://github.com/BobbyShmurner) for [this template](https://github.com/Lauriethefish/quest-mod-template)
