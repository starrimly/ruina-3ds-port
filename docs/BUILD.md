# Build from your own copy · 自备素材构建

The public build target is a Homebrew Launcher **3DSX**. The CIA in Releases was packaged separately. The source tree excludes artwork, the HOME model, original Japanese script data, fonts, music, private review files and the compiled RomFS.

## 1 · 原作和工具

以下流程在 Windows 上从仓库根目录运行。路径和文件名按日版 1.21 匹配。请自行取得有权使用的原作和 RPG Maker 2000 RTP。保留原日文文件名和目录层级。其他版本、覆盖式汉化包或不同版本的 XML 导出可能无法通过哈希检查。

| 位置 | 放入的内容 |
| --- | --- |
| `work/ja/Ruina121/game/` | [日版游戏](https://www.freem.ne.jp/win/game/2037)的运行目录。这一层应直接看到 RPG_RT.ldb、RPG_RT.lmt 和 Map 文件 |
| `work/rtp/RTP2000/` | [RTP2000](https://rpgmakerofficial.com/support/rtp/) 资源根目录 |
| `work/lcf2xml.exe` | [liblcf 的 Windows 转换器](https://ci.easyrpg.org/job/liblcf-win32/)，本版使用的 SHA-256 为 `5822020672595ecc046a79be1ce7f3a4d76e33453575e271ea7c5dce6467ab8a` |
| `work/soundfonts/gm.sf2` | 自备的 General MIDI 音色库 |
| `assets_native/icon.png` | 自己制作的 48 × 48 PNG 图标 |

先准备 Python 3.11+、CMake、Ninja、支持 C++17 的编译器。掌机输出另需 Docker Desktop 的 Linux 容器、devkitPro 3DS 工具链、g++ 和 FluidSynth。将 fluidsynth 加入 PATH 或放入 `work/fluidsynth.exe`。准备 Noto Sans SC、Noto Serif SC 及覆盖日文的字体，必要时调整 `tools/bake_font_bin.py` 顶部的本地路径。

## 2 · 从日版生成数据

```powershell
$env:PYTHONUTF8 = '1'
python -m pip install Pillow fonttools numpy
python -B -X utf8 tools/prepare.py
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DRUINA_LONG_TESTS=ON
cmake --build build -j3
ctest --test-dir build -R 'presentation|battle|story_.*_natural|save' -j3 --output-on-failure
```

`prepare.py` 将 73 个文件复制到工作目录后调用转换器，核对 932 个文件的输入索引，生成五个与版本相关的 C++ 数据表，再编译事件、数据库、地图和双语文本。原始目录只读。不要提交生成的文件。索引中保存路径、大小、摘要和引用位置。

未改动译文时，`work/bake/ruina.strings` 的 SHA-256 应为 `fd5bc53f653ca16ceeb9dc235fd806e163d6aca3485f42f0b785d0abda26d3ab`。出现错误时先看首个报错的文件名或译文编号。请保留项目的校验。

## 3 · 打包 3DSX

Use a devkitARM image with 3ds-opus installed. Set RUINA_OPUS to the path of your host libopus DLL. The release uses compact audio.

```powershell
docker pull devkitpro/devkitarm
python -B -X utf8 tools/bake_font_bin.py
python -B -X utf8 tools/bake_textures.py
python -B -X utf8 tools/bake_audio.py
python -B -X utf8 tools/compact_music.py
pwsh -NoProfile -File tools/bake_battle_paper.ps1
python -B -X utf8 tools/stage_romfs.py
docker run --rm -v "${PWD}:/repo" -w /repo devkitpro/devkitarm bash scripts/docker_build_3ds.sh
```

每一步成功后再继续。导出到 `dist/ruina-3ds.3dsx`。重新打包时先移走之前的 `baked_romfs/`。本地字体和音色库可能改变字形及配乐音色。HOME 横幅属于 CIA，3DSX 无需横幅文件。请勿把带有本地素材的构建目录提交到 Git。

## English quick guide

Use Windows, the original Japanese 1.21 files, RTP2000 and the paths in the table above. The game folder must contain RPG_RT.ldb directly. Put your own GM SoundFont and 48 × 48 icon in the indicated locations. Install the compiler, Python, Ninja and CMake, then run section 2. For handheld builds, install Docker Desktop, FluidSynth and fonts covering both languages. Adjust the local paths at the top of the font baker as needed. Run section 3 in order. Move any old staged RomFS aside before rebuilding.

The data compiler checks all input hashes, recreates the generated headers and joins local Japanese records to the [Chinese catalog](../translations/README.md). The four natural routes use prepared decisions and a fixed seed. They exercise game logic without testing the physical display or touch panel.

### 校验范围 · Verification scope

v1.0 发布时，使用自备日版和 RTP 重新生成五张源码表、六个数据文件和全部中文记录，与安装版的输入逐字节比对通过。独立的 PC 构建通过上述七项检查。音频转换完成后，可以运行 `ctest --test-dir build -j3 --output-on-failure` 执行v2.0 的 26 项测试。压力报告保存在 `build/gate2_runtime.json`。3DSX 交叉编译复用了本地转换好的字库、纹理与音频。若要单独验证双声道写入和读回，运行 `python -B tests/test_home_stereo.py`。该检查不依赖浮城模型。

For v1.0 the generated game tables and bilingual data were checked against the packaged inputs. The handheld build reused locally converted fonts, textures and audio. The optional HOME writer expects the original project banner locally, which is excluded from this repository and is unnecessary for 3DSX builds.
