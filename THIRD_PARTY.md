# Credits, Rights & Takedown Notices · 署名、版权与侵删联系

[Ruina 廃都の物語](https://www.freem.ne.jp/win/game/2037) was created by **枯草章吉**. The story, characters, illustrations, music, sound effects, and other original or third-party assets belong strictly to their respective creators and copyright holders. Please keep the original Japanese v1.21 readme, including its `使用素材` credits section, alongside your personal copy. This is an independent, non-commercial fan project with no affiliation to the original author, Gotcha Gotcha Games / RPG Maker, Freem!, or Nintendo.

The [MIT license](LICENSE) covers **only** the original engine source code and build/test tooling contributed here. It does **not** license or grant any rights in the original game, RPG Maker 2000 RTP, artwork, screenshots, music, SoundFonts, fonts, Nintendo software, or packaged game assets. The Simplified Chinese catalog (`translations/zh-CN.json`) is indexed by SHA-256 hashes of the local Japanese text for community translation review only; no rights over the underlying work are granted.

## Rights Holders & Takedown Contact · 权利人联系与侵删声明

- **English**: If you are a copyright holder or authorized representative and wish to request attribution correction or removal of any file, translation entry, screenshot, or release attachment, please open an issue in [GitHub Issues](https://github.com/starrimly/ruina-3ds-port/issues) or reach out via the [maintainer's GitHub profile](https://github.com/starrimly), stating the work title and affected file or release tag. **Verified rights-holder requests are prioritized for immediate removal or correction.** Please do not attach private identity documents in public discussions. Commercial use or extracting original assets from any release package is strictly prohibited.
- **简体中文**：原作及各素材的权利均归各自版权方所有。本仓库的 MIT 许可仅适用于自研引擎代码与工具链，严禁商用或从发布附件中拆取原作素材另行使用。若您是权利人或授权代表，希望更正署名或要求移除内容（侵删），请在 [GitHub Issues](https://github.com/starrimly/ruina-3ds-port/issues) 标明涉及的文件或版本号及作品名称，或通过 [维护者主页](https://github.com/starrimly) 联系；**收到权利人通知后将第一时间优先下架并核对处理。** 请勿在公开讨论中附上私人证明材料。

## Toolchain & External Dependencies · 工具链与外部依赖

- [devkitPro](https://devkitpro.org/) provides devkitARM, libctru, Citro2D, Citro3D, and the 3DS utilities.
- [EasyRPG liblcf](https://github.com/EasyRPG/liblcf) supplies the offline LCF-to-XML converter (`lcf2xml`).
- [FluidSynth](https://www.fluidsynth.org/) renders MIDI during local preparation. Supply a compatible General MIDI SoundFont with appropriate permissions.
- [Noto CJK](https://github.com/notofonts/noto-cjk) (SIL OFL 1.1) and locally available fallback fonts provide glyph rasterization during local builds. Font binaries and baked atlases are excluded from this repository.
- [RPG Maker 2000 RTP](https://rpgmakerofficial.com/support/rtp/) is a separate user-supplied dependency. Use only resources you are permitted to use.

## Opus

Music decoding uses `libopus`. See [libopus-COPYING.txt](libopus-COPYING.txt) for copyright and license terms.
