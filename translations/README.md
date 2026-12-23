# 简体中文译文

[zh-CN.json](zh-CN.json) 收录 v2.0 使用的简体中文。包含 23,952 条事件及数据库记录，另有 378 条动态名称。文件含后期剧情和谜题答案，请留意剧透。

每条记录用稳定的事件或数据库编号定位。原文只保留 SHA-256，编译时从用户提供的日文 1.21 中匹配。译文与原文相同的 560 条记录用 `null` 表示，读取时沿用本地原文。状态 1 和 2 都还需要人工校对。

要改一句话，只需改对应的 `zh`。保留变量、换行、颜色及姓名控制符的次序。已有本地数据时运行 `python -X utf8 tools/compile_zh.py` 重新编译。工具会拒绝原文版本错配、空白译文或控制符不一致的记录。如果修改涉及新字，还要重建字体。

提交校对时请附记录编号、场景、原意和建议。遇到分支台词，请写明同行角色和触发条件。请勿把日文脚本、游戏包或存档提交到仓库。

## Chinese catalog

Edit the `zh` field only. A null value reuses the local Japanese string. The compiler checks source hashes and control sequences before rebuilding the bilingual table. Both status values represent working translations awaiting review. Please identify the relevant scene and party when proposing a correction.

## 参与翻译

本项目允许复制、修改和分享贡献者有权许可的中文译文部分，保留项目来源与本说明即可。这项许可不包括日文原作、人物、美术和音乐，也不代替原作者对作品的授权。

You may copy, modify and share the contributors’ own Chinese translation work where they hold the rights to grant this permission. Keep the source attribution and this notice. This permission does not extend to the underlying Japanese work or its assets.
