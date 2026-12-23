# 废都物语 3DS · Ruina v1.0

[简体中文说明](https://github.com/starrimly/ruina-3ds-port/blob/main/README.zh-CN.md) · [English guide](https://github.com/starrimly/ruina-3ds-port/blob/main/README.md) · [自备素材构建](https://github.com/starrimly/ruina-3ds-port/blob/main/docs/BUILD.md)

从霍尔姆出发，第一次走进洞窟时，试试按 Y 展开地图，再按 X 拿起笔。给暂时打不开的门画个圈。等你找到钥匙回来，那个圈还在。

这是《Ruina 廃都の物語》日版 1.21 的非官方 3DS / 2DS 原生移植。游戏内提供简体中文、日文及日中对照。

## 安装与升级

下载 **ruina-3ds-v1.0.cia**，大小为 374,227,904 字节。将文件复制到掌机 SD 卡的 `/cias/`，在已支持自制软件的系统上安装。HOME 菜单选中浮城图标时会播放双声道短曲《雾城初晓》。

从测试版升级，请先备份 `/ruina3ds/` 整个目录。建议保留原槽位，另存空槽并读回确认。旧程序可能无法读取新格式的改名档与事件档。

## 在掌机上玩

- **地图**　点一下移动，再点一下调查。X 切换线、圈和橡皮，SELECT 撤销，R 暂时收起笔迹。
- **阅读**　L 换语言，Y 回看。上下换记录，左右键或横划翻长页。
- **战斗**　先点选敌人，再点一次确认。Y 暂停看战报，按 B 从同一帧继续。按 A 跳过当前行动，按住 A 或 R 快进。
- **装备**　攻击、防御、精神、敏捷分列显示。双手武器替换盾牌时，预览会一并计算失去的防御。
- **显示**　可选标准 2D、宽屏 2D 和自动立体。支持裸眼 3D 的机型需在自动档关闭纯净模式。标题画面单独按 SELECT 可恢复标准。

## 验证与已知限制

四条路线从新游戏开始，固定种子 42，使用预先安排的补给、战术和解谜步骤。都通过 TRUE 结局及通关存档读回，没有安排循环刷级。

| 出身 | 遭遇 | 回合 | 最终战回合 |
| --- | ---: | ---: | ---: |
| 骑士 | 117 | 541 | 21 |
| 盗贼 | 115 | 571 | 21 |
| 贤者 | 136 | 637 | 22 |
| 神殿 | 127 | 687 | 21 |

公开源码重新构建后，23 项测试全部通过，含 9 项剧情回放和独立压力测试。两种模拟器配置各完成 45 秒启动检查。HOME 音频已从安装包读回，左右声道与源文件一致。中文全篇人工校对和实体机验收尚未完成。请特别留意旧机性能、合盖恢复、立体重影及 HOME 实际播放。

## English

This is the first v1.0 release of the native 3DS and 2DS port of *Ruina*. In-game text is Japanese, Simplified Chinese or both side by side. The lower screen doubles as a writable map and a battle journal. The upper display supports standard 2D, wide 2D and stereoscopic depth on compatible systems.

Back up `/ruina3ds/` before upgrading. Install the CIA using your usual homebrew setup. Use an empty save slot first. Press L for language, Y for the map or history and SELECT at the title to return to standard 2D.

All 23 tests passed on a fresh source build, including four fixed-seed routes without dedicated grinding. Physical console performance, sleep and resume, stereo comfort, HOME audio and full human review of the translation remain open.

**SHA-256** · `ruina-3ds-v1.0.cia`

```
53fee2d9716af46aeaf334155c42a9097cb5da9525b5ad351a0715bbf9892301
```

感谢枯草章吉、原作素材作者、中文玩家社区、Gemini Neon 和 **6.3 Astra**。本项目为非商业同人移植，自研代码采用 MIT 许可，游戏及素材权利归原作者和相关权利人所有，如有侵权或需更正署名请联系优先下架（侵删）。[署名、版权与侵删联系 / Credits & takedown requests](https://github.com/starrimly/ruina-3ds-port/blob/main/THIRD_PARTY.md)
