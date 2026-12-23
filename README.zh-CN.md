<p align="center">
  <img src="docs/assets/lamplight.jpg" alt="《灯亮以后》宣传片画面，双屏掌机上的废都物语" width="92%">
</p>

<h1 align="center">废都物语 · Nintendo 3DS</h1>

<p align="center"><em>从霍尔姆出发。带一盏灯，给地图留几笔空白。</em></p>

<p align="center">
  <img alt="3DS and 2DS" src="https://img.shields.io/badge/Nintendo-3DS_%2F_2DS-923F35?style=flat-square">
  <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B17-libctru_%2B_Citro2D-415D62?style=flat-square">
  <img alt="Japanese and Chinese" src="https://img.shields.io/badge/Text-JA_%2F_ZH_%2F_Dual-896439?style=flat-square">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0"><img alt="v2.0" src="https://img.shields.io/badge/Release-v2.0-C9A765?style=flat-square"></a>
  <a href="LICENSE"><img alt="MIT code" src="https://img.shields.io/badge/Code-MIT-4B6449?style=flat-square"></a>
</p>

<p align="center"><a href="README.md">English</a> · <strong>简体中文</strong></p>

<p align="center">
  <a href="https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0">下载 v2.0</a> ·
  <a href="docs/RELEASE_v2.0.md">版本说明</a> ·
  <a href="docs/BUILD.md">自备素材构建</a> ·
  <a href="translations/README.md">中文译文</a> ·
  <a href="https://www.freem.ne.jp/win/game/2037">原作发布页</a>
</p>

---

枯草章吉的《废都物语》里，有时最值得记下的，是一条眼下还走不通的路。

在 3DS 上，洞窟和同行者的对话留在上屏。按 **Y**，下屏就成了摊开的地图。给岔路画个圈，在没开过的门边留个记号，收起笔，接着往前走。下次回来，记号还在。

这是基于日版 **《Ruina 廃都の物語》1.21** 制作的非官方原生移植。游戏沿用原作的插画、音乐和事件，提供日文、简体中文及日中对照。掌机端用 C++17 编写，事件解释、战斗、存档和两块屏幕的绘制都在本机完成。

## 第一次出发

在 [v2.0 下载页](https://github.com/starrimly/ruina-3ds-port/releases/tag/v2.0) 取 `ruina-3ds-v2.0.cia`。请在已经支持安装自制软件的掌机上使用。把文件放到 SD 卡的 `/cias/`，用现有的安装工具安装，回到 HOME 菜单选中图标。浮城出现时会响起一小段《雾城初晓》。

升级前，先备份整份 `/ruina3ds/`。游戏有六个存档槽，建议第一次存到空槽，重新读档确认队伍、地点和地图批注。新版本的改名档和事件档可能无法在旧版中读回。

| 想做的事 | 操作 |
| --- | --- |
| 走动、调查 | 方向键移动白框，A 调查。也可以在展开的地图上点一下移动，再点同一处调查 |
| 标记地图 | Y 展开，X 落笔。再按 X 切换线、圈、橡皮。画圈时从圆心向外拖 |
| 暂时收起笔迹 | R 隐藏或恢复批注。SELECT 撤销上一笔，B 结束书写 |
| 看背包和队伍 | B 打开菜单，或点下屏的道具、技能、装备。换装前可以对照四项属性的增减 |
| 找操作说明 | 探索中按 SELECT，或点下屏的「操作说明」 |
| 输入名字 | Y 翻页，B 退格，START 确定。片假名集中在前两页 |

![地图、队伍与战报](docs/assets/journal.png)

## 一句话，读两遍

按 **L** 可随时换语言。对照模式把日文留在上屏，中文放在下屏。碰到没看清的人名，按 **Y** 回看，方向键上下换记录，左右翻长页，触笔横划也可以。切换语言不会替你说完下一句。A 展开或继续，长按 R 快进。

![日文、中文与对照阅读](docs/assets/reading.png)

## 战斗中途也能翻战报

点一次敌人先看目标，再点同一只或按 A 确认。上屏看动作，下屏看队伍的 HP、MP 和最近两次行动。弱点、格挡、暴击会记进战报。重击多停一瞬，挥空时敌人侧身避开。

按 Y 或点右上角暂停。战报保留最近 16 条已播放的记录，按 B 或 Y 回到刚才那一击。按 A 跳过当前动作，长按 A 或 R 快进。战斗结束后，在探索手册或对话回看中按 X，还能翻到上一场。

![队伍状态、战斗命令和选敌](docs/assets/combat.png)

*封面取自宣传片《灯亮以后》。以上为开发期间的模拟器画面，个别文字和按钮位置与 v2.0 有差异。*

## 上屏怎么选

| 设置 | 适合的场景 |
| --- | --- |
| 标准 400 × 240 | 固定 2D。初代 2DS 使用这一档 |
| 宽屏 800 × 240 | 支持的机型可提高水平采样，仍为 2D，地图范围和触摸坐标不变 |
| 自动 | 在有立体屏的 3DS 上关闭纯净模式，选柔和或标准景深，从零慢慢推高滑块 |

立体模式把战斗背景、远近敌人和局部特效分开，目标框跟着敌人走。读字时景深收浅，文字和数字固定在屏幕平面。滑块归零立即切回 2D。若比例异常，在标题画面单独按 SELECT 恢复标准显示。

## 版本与校对

v1.0 中，骑士、盗贼、贤者和神殿四种出身均以固定种子跑通不刷级路线，合计 495 次遭遇、2,436 回合，包含通关存档读回。自动回放使用预先选定的行动和谜题答案。长时间实机运行、不同机型的立体舒适度、HOME 扬声器听感和中文逐句校对仍需验证。

[中文译文](translations/README.md)按事件编号公开。报错请写明游戏版本、机型、出身、地点、同行角色和复现步骤。涉及剧情的内容请折叠，避免剧透。

## 致谢

感谢**枯草章吉**写下《废都物语》，也感谢原作中每一位绘图、作曲和素材作者。感谢中文玩家多年来整理的专名、攻略与讨论，感谢 **Gemini Neon** 和 **6.3 Astra** 对这次移植的帮助。

自研引擎和工具采用 [MIT 许可](LICENSE)。原作与第三方素材的权利归各自作者所有。项目与原作者及任天堂没有隶属关系。[第三方说明及权利联系](THIRD_PARTY.md)
