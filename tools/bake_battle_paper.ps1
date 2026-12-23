$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot/.."
$d='work/bake/battle_paper'
New-Item -ItemType Directory -Force $d | Out-Null
python -B -X utf8 -c "from tools.textures import _xyz;from pathlib import Path;raw=_xyz(Path('work/ja/Ruina121/game/Panorama/背景・テキスト.xyz').read_bytes());assert raw[2:]==(320,240);Path('$d/source.bin').write_bytes(raw[1])"
if($LASTEXITCODE){throw 'handbook'}
g++ -std=c++17 -O2 tools/battle_paper.cpp -o "$d/paper.exe"
if($LASTEXITCODE){throw 'compiler'}
& "$d/paper.exe" "$d/source.bin" "$d/paper.ppm"
if($LASTEXITCODE){throw 'paper'}
$docker = $env:RUINA_DOCKER
if (!$docker) { $docker = (Get-Command docker -ErrorAction SilentlyContinue).Source }
if (!$docker) { $docker = Join-Path $env:ProgramFiles 'Docker/Docker/resources/bin/docker.exe' }
& $docker run --pull never --rm --network none -v "$(Resolve-Path $d):/data" -w /data devkitpro/devkitarm:latest tex3ds -f rgb565 -z auto -p preview.png -o battle_paper.t3x paper.ppm
if($LASTEXITCODE){throw 'tex3ds'}
Copy-Item "$d/battle_paper.t3x" assets_native/
