# 四条不刷级路线 · Route replays

这些文件会透露谜题步骤和通关路线。想自己探索的玩家可以跳过本目录。

v1.0 固定使用 [r29](r29/) 的四个输入文件，起始随机种子为 42。保留原文件名可以在改动战斗演出或事件处理之后复用相同输入。旧路线另见 [r28](r28/)，其中有专门检查多周目和重复遭遇的长回放。

完成[本地构建](../../docs/BUILD.md)中的 PC 步骤后，可以从仓库根目录运行骑士线。

```powershell
New-Item -ItemType Directory -Force work/traces | Out-Null
./build/story_route.exe tests/routes/r29/knight_natural.txt work/traces/knight.log
python -X utf8 tools/audit_r29_routes.py work/traces knight
```

要检查全部四条，可用下列命令。日志只保存在本地。

```powershell
New-Item -ItemType Directory -Force work/traces | Out-Null
foreach ($hero in 'knight','outlaw','sage','temple') {
    ./build/story_route.exe "tests/routes/r29/${hero}_natural.txt" "work/traces/$hero.log"
    if ($LASTEXITCODE) { throw "$hero replay failed" }
}
python -X utf8 tools/audit_r29_routes.py work/traces
```

检查会比对输入和遭遇顺序，统计每战回合，并检查结局与通关存档。路线会休息、撤退、锻造、换装，也会使用道具。工具会标记反复三次并增加遭遇的短循环。遇到两次同类敌人本身不会被视作刷级。

These traces use a fixed seed, known puzzle solutions and planned party decisions. They exercise the shared game logic and clear-save round trip. They do not measure touch accuracy, frame rate or how long a first playthrough takes. The numbers are listed in the [release notes](../../docs/RELEASE_v1.0.md).
