# Credits

Projects whose code or ideas Ampify uses. One line per project.

| Project | License | What is used | Where |
|---|---|---|---|
| [quickjs-ng](https://github.com/quickjs-ng/quickjs) 0.18.0 | MIT | The JavaScript engine, vendored without changes | `vendor/quickjs/` |
| [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) and the part of [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear) it needs | MIT | The time stretch that brings a song to the next one's tempo in AutoMix, vendored without changes | `vendor/signalsmith/` |
| [libwebp](https://github.com/webmproject/libwebp) 1.6.0 | BSD-3-Clause | The encoder of the animated covers shown in Discord, vendored without changes | `vendor/libwebp/` |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.24.4 | MIT | The C interface Sing's Studio quality runs its model with: the headers, vendored without changes; the DirectML library is downloaded on first use | `vendor/onnxruntime/`, `src/core/kit/sing_pack.hpp` |
| [Ultimate Vocal Remover](https://github.com/Anjok07/ultimatevocalremovergui)'s UVR-MDX-NET-Voc_FT model | MIT | The model that separates the voice in Sing's Studio quality, downloaded on first use from UVR's model repository | `src/core/kit/sing_pack.hpp` |
| [AMExclusive](https://github.com/AntiOblivionis/AMExclusive) | MIT | Ideas: access to the window through `GetAppProperty`, the UI thread through `DispatcherQueue`, page discovery, the interfaces of the `AMP.Services.Player` player | `src/win/` |
| [Ampify Playlist Workshop](https://github.com/YikNYak/ampify-playlist-workshop) by YikNYak | | The idea: bringing playlists of other services into Apple Music from Ampify, and having Spotify play along without sound | `examples/playlist-import/`, `examples/spotify-follow/` |
| [Spicetify](https://github.com/spicetify/cli) | LGPL-2.1 | Ideas: commands, configuration, the extension API, the marketplace, the `color.ini` format | `src/core/theme/spicetify.cpp`, `docs/themes/spicetify.md` |
| [Windhawk](https://github.com/ramensoftware/windhawk) and its mods | GPL-3.0 (mods: their own licenses) | Ideas: XAML stylers, and the reference mod for Atmos leveling | `extensions/atmos-leveler/` |

Ampify copies ideas from the last three projects, not code. Before taking any file or code from a repository, read its license
and add the attribution it asks for.

Apple Music, Dolby Atmos, FairPlay and Spotify are trademarks of their owners. Ampify is not affiliated with or endorsed by
them.
