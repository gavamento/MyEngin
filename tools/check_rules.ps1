# check_rules.ps1 — コーディング規則の静的検査 (engine_spec.md 11.2)
# 実行: pwsh -File tools\check_rules.ps1  (違反があれば exit 1)
# -SourceRoot: ソース走査型の規則 (1 / 2 / 7 / 8 / 10-a) が見るルートを差し替える。違反を仕込んだ
#   フィクスチャで「正規表現が実際に当たるか」を確かめるためのもの (規則 1 と 7 は、当たらない
#   正規表現のまま何か月も 0 件を返し続けていた)。リポジトリ固定パスを読む規則は影響を受けない
# -McpSourceDir: 規則 15-c / 15-d / 15-e が見る tools\mcp\src を差し替える (同じ目的。違反を仕込んだ一時コピー用)
# -ReplayVerifyBat: 規則 15-e が見る replay_verify.bat を差し替える (同上)
param([string]$SourceRoot = '', [string]$McpSourceDir = '', [string]$ReplayVerifyBat = '')
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$srcDirs = @("$repo\src")
if ($SourceRoot -ne '') { $srcDirs = @($SourceRoot) }
$errors = 0
$warnings = 0

function Get-Sources {
    Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp' }
}

Write-Host "=== MyEngine coding rule check (spec 11.2) ==="

# C++ ソースの行から // コメント部を除去して検査する (コメント内の言及は許容)
function Test-CodeLines([System.IO.FileInfo]$file, [string]$pattern, [string]$rule, [string]$msg) {
    $lineNo = 0
    foreach ($line in [System.IO.File]::ReadLines($file.FullName)) {
        $lineNo++
        $code = ($line -split '//', 2)[0]
        if ($code -match $pattern) {
            Write-Host "ERROR [$rule] $($file.FullName):${lineNo}: $msg"
            $script:errors++
        }
    }
}

# 規則 8: エンジン RNG 以外の乱数禁止
foreach ($f in Get-Sources) {
    Test-CodeLines $f '\brand\s*\(\s*\)|\bsrand\s*\(|std::random_device|std::mt19937' 'rule 8' 'use engine Pcg32 instead'
}

# 規則 1: ロジックの #ifdef _DEBUG 分岐禁止 (許可リスト: 診断出力のみのファイル)
# EditorMain.cpp: スプラッシュに出す構成名 ("Debug" / "Release") の表示文字列を選ぶだけで、シミュレーション状態に触れない
$debugWhitelist = @('GraphicsDevice.cpp', 'EditorMain.cpp')
foreach ($f in Get-Sources) {
    if ($debugWhitelist -contains $f.Name) { continue }
    $hits = Select-String -Path $f.FullName -Pattern '#\s*(if|ifdef|ifndef|elif|elifdef|elifndef)\b.*\b(_DEBUG|NDEBUG)\b'
    foreach ($h in $hits) {
        Write-Host "ERROR [rule 1] $($h.Path):$($h.LineNumber): $($h.Line.Trim())"
        $script:errors++
    }
}

# 規則 2: assert 内の副作用 (CRT assert 自体を禁止 — MYE_CHECK を使う)
foreach ($f in Get-Sources) {
    $hits = Select-String -Path $f.FullName -Pattern '^\s*assert\s*\('
    foreach ($h in $hits) {
        Write-Host "ERROR [rule 2] $($h.Path):$($h.LineNumber): use MYE_CHECK instead of assert"
        $script:errors++
    }
}

# 規則 4: /fp:fast 禁止 (ビルド設定 — 実際の設定値のみ検査、XML コメントは無視)
$buildFiles = Get-ChildItem -Recurse -File "$repo\build" | Where-Object { $_.Extension -in '.vcxproj', '.props' }
foreach ($f in $buildFiles) {
    $hits = Select-String -Path $f.FullName -Pattern '<FloatingPointModel>Fast|<AdditionalOptions>[^<]*fp:fast'
    foreach ($h in $hits) {
        Write-Host "ERROR [rule 4] $($h.Path):$($h.LineNumber): /fp:fast is forbidden"
        $script:errors++
    }
}

# 規則 7 (参考警告): unordered コンテナの走査 (順序がロジックに影響しないか要確認)
# 宣言から変数名を集め、その名前を range-for / begin() で回している行を拾う。
# for 文に型名が現れる書き方だけを見ていた頃は `for (auto& kv : table_)` を 1 件も拾えなかった。
# 名前を集める範囲はそのファイルと同名ヘッダだけ — 別ヘッダで宣言されたメンバの走査は拾えない
$unorderedType = 'unordered_(?:map|set|multimap|multiset)\s*<.*>'
function Get-UnorderedNames([string]$path) {
    $names = @{}
    if (-not (Test-Path -LiteralPath $path)) { return $names }
    $types = @($unorderedType)
    $lines = [System.IO.File]::ReadAllLines($path)
    # using Alias = std::unordered_map<...>; で付けた別名の宣言も同じ扱いにする
    foreach ($line in $lines) {
        $code = ($line -split '//', 2)[0]
        if ($code -match ('\busing\s+(\w+)\s*=.*' + $unorderedType)) { $types += ('\b' + $Matches[1] + '\b') }
    }
    $declRe = '(?:' + ($types -join '|') + ')\s*[&*]?\s*(\w+)\s*(?:;|=|\{|\(|,|\))'
    foreach ($line in $lines) {
        $code = ($line -split '//', 2)[0]
        foreach ($m in [regex]::Matches($code, $declRe)) { $names[$m.Groups[1].Value] = $true }
    }
    return $names
}
foreach ($f in Get-Sources) {
    $names = Get-UnorderedNames $f.FullName
    if ($f.Extension -eq '.cpp') {
        $header = Get-UnorderedNames ([System.IO.Path]::ChangeExtension($f.FullName, '.h'))
        foreach ($k in $header.Keys) { $names[$k] = $true }
    }
    if ($names.Count -eq 0) { continue }
    $alt = ($names.Keys | ForEach-Object { [regex]::Escape($_) }) -join '|'
    $iterRe = 'for\s*\((?:[^;:]|::)*:(?!:)[^;]*\b(?:' + $alt + ')\b|\b(?:' + $alt + ')\s*(?:\.|->)\s*c?begin\s*\('
    $lineNo = 0
    foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
        $lineNo++
        $code = ($line -split '//', 2)[0]
        if ($code -match $iterRe) {
            Write-Host "WARN  [rule 7] $($f.FullName):${lineNo}: unordered iteration (verify order-independence)"
            $script:warnings++
        }
    }
}

# 規則 9: C++ と HLSL で共有する定数の一致
# (食い違うと定数バッファ不一致やトラバーサル破綻として静かに壊れる)
# ★どのグループも、食い違ってもコンパイルも実行も通る (張られていないスロットは 0 を返す /
#   CB がずれても絵は出る)。ここの機械照合が唯一の防波堤なので、各グループには症状だけ書く
$constGroups = @(
    @{
        label = 'kMaxBones / MYE_MAX_BONES'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'            = 'constexpr\s+int\s+kMaxBones\s*=\s*(\d+)'
            'assets\shaders\forward_skinned.hlsl'          = '#\s*define\s+MYE_MAX_BONES\s+(\d+)'
            'assets\shaders\deferred_gbuffer_skinned.hlsl' = '#\s*define\s+MYE_MAX_BONES\s+(\d+)'
            'assets\shaders\shadow_depth_skinned.hlsl'     = '#\s*define\s+MYE_MAX_BONES\s+(\d+)'
            'assets\shaders\group_mask_skinned.hlsl'       = '#\s*define\s+MYE_MAX_BONES\s+(\d+)'
            'assets\shaders\MyEngineSurface.hlsli'         = '#\s*define\s+MYE_MAX_BONES\s+(\d+)'
        }
    },
    @{
        label = 'kEmissiveMaxIntensity / MYE_EMISSIVE_MAX'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kEmissiveMaxIntensity\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'       = '#\s*define\s+MYE_EMISSIVE_MAX\s+(\d+)'
        }
    },
    @{
        label = 'kRtStackDepth / MYE_RT_STACK_DEPTH'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtStackDepth\s*=\s*(\d+)'
            'assets\shaders\rt_common.hlsli'           = '#\s*define\s+MYE_RT_STACK_DEPTH\s+(\d+)'
        }
    },
    @{
        label = 'kRtMaxVisit / MYE_RT_MAX_VISIT'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtMaxVisit\s*=\s*(\d+)'
            'assets\shaders\rt_common.hlsli'           = '#\s*define\s+MYE_RT_MAX_VISIT\s+(\d+)'
        }
    },
    # M67: ReflectionClass の段数。C++ 側が Material の範囲チェック (欠損・範囲外 = 4) に、
    # HLSL 側が色分けと再利用パラメータ表の添字に使う。食い違うと「クラス 4 の物体が
    # 表の外を読む」= 未初期化のパラメータで再利用する、という静かな壊れ方をする
    @{
        label = 'kRtReflClassCount / MYE_RT_REFL_CLASS_COUNT'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtReflClassCount\s*=\s*(\d+)'
            'assets\shaders\rt_common.hlsli'           = '#\s*define\s+MYE_RT_REFL_CLASS_COUNT\s+(\d+)'
        }
    },
    # RT デバッグ表示の番号のうち rt_debug.cs が自分で描く 3 つ。食い違うと、メニューで選んだのと
    # 別の表示 (インスタンス ID の色) が黙って出る
    @{
        label = 'rtdebug::kBvhHeat / MYE_RT_DEBUG_BVH_HEAT'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int32_t\s+kBvhHeat\s*=\s*(\d+)'
            'assets\shaders\rt_debug.cs.hlsl'          = '#\s*define\s+MYE_RT_DEBUG_BVH_HEAT\s+(\d+)'
        }
    },
    @{
        label = 'rtdebug::kHitNormal / MYE_RT_DEBUG_HIT_NORMAL'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int32_t\s+kHitNormal\s*=\s*(\d+)'
            'assets\shaders\rt_debug.cs.hlsl'          = '#\s*define\s+MYE_RT_DEBUG_HIT_NORMAL\s+(\d+)'
        }
    },
    @{
        label = 'rtdebug::kPrimaryClass / MYE_RT_DEBUG_PRIMARY_CLASS'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int32_t\s+kPrimaryClass\s*=\s*(\d+)'
            'assets\shaders\rt_debug.cs.hlsl'          = '#\s*define\s+MYE_RT_DEBUG_PRIMARY_CLASS\s+(\d+)'
        }
    },
    # M67: 空間再利用のタップ数の上限。HLSL 側は [loop] の静的上限 (これを超えるタップは
    # 黙って落ちる)、C++ 側はクラス表の検査に使う。食い違うと「クラス表の taps は 12 なのに
    # 実際は 8 本しか撃っていない」= 絵は出るがノイズだけ増える、という静かな壊れ方をする
    @{
        label = 'kRtRestirMaxTaps / MYE_RT_RESTIR_MAX_TAPS'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtRestirMaxTaps\s*=\s*(\d+)'
            'assets\shaders\rt_restir_common.hlsli'    = '#\s*define\s+MYE_RT_RESTIR_MAX_TAPS\s+(\d+)'
        }
    },
    # M67f: 空間タップの回転角ハッシュの第 3 成分。**フレーム番号を混ぜない**のが要点で、
    # 値そのものは何でもよいが C++ と HLSL で違うと「C++ の定数を直したのに絵が変わらない」
    # (= HLSL 側の数字が生きている) という追いにくい形でずれる
    @{
        label = 'kRtRestirTapSeed / MYE_RT_RESTIR_TAP_SEED'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtRestirTapSeed\s*=\s*(\d+)'
            'assets\shaders\rt_restir_common.hlsli'    = '#\s*define\s+MYE_RT_RESTIR_TAP_SEED\s+(\d+)'
        }
    },
    @{
        label = 'kRtTemporalMaxHistory / MYE_RT_TEMPORAL_MAX_HISTORY'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtTemporalMaxHistory\s*=\s*(\d+)'
            'assets\shaders\rt_temporal.cs.hlsl'       = '#\s*define\s+MYE_RT_TEMPORAL_MAX_HISTORY\s+(\d+)'
        }
    },
    @{
        label = 'kRtAtrousRadius / MYE_RT_ATROUS_RADIUS'
        sites = @{
            'src\Engine\Renderer\RayTracing\RtTypes.h' = 'constexpr\s+int\s+kRtAtrousRadius\s*=\s*(\d+)'
            'assets\shaders\rt_atrous.cs.hlsl'         = '#\s*define\s+MYE_RT_ATROUS_RADIUS\s+(\d+)'
            'assets\shaders\rt_variance.cs.hlsl'       = '#\s*define\s+MYE_RT_ATROUS_RADIUS\s+(\d+)'
            'assets\shaders\rt_shadow_filter.cs.hlsl'  = '#\s*define\s+MYE_RT_ATROUS_RADIUS\s+(\d+)'
        }
    },
    # M96b: かき乱しフィールドの描画の共有定義 (層の数・CB の大きさ・束縛番号)。食い違うと霧の濃さや読むテクスチャがずれる (絵は出る)
    @{
        label = 'kDisturbanceMaxLayers / MYE_DFLD_MAX_LAYERS'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceMaxLayers\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_MAX_LAYERS\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceFieldCbBytes / MYE_DFLD_CB_BYTES'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceFieldCbBytes\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_CB_BYTES\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceSrvFlowSlot / MYE_DFLD_SRV_FLOW'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceSrvFlowSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_SRV_FLOW\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceSrvAuxSlot / MYE_DFLD_SRV_AUX'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceSrvAuxSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_SRV_AUX\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceSamplerSlot / MYE_DFLD_SAMPLER'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_SAMPLER\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceCbSlot / MYE_DFLD_CB'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kDisturbanceCbSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_common.hlsli' = '#\s*define\s+MYE_DFLD_CB\s+(\d+)'
        }
    },
    # M96g: Volume (3D) の描画の共有定義 (個数・CB の大きさ・束縛番号)。食い違うと Volume の霧が出ない / 別の Volume を読む (絵は出る)
    @{
        label = 'kDisturbanceMaxVolumes / MYE_DFLD_VOL_MAX'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceMaxVolumes\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_MAX\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceVolumeCbBytes / MYE_DFLD_VOL_CB_BYTES'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceVolumeCbBytes\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_CB_BYTES\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceVolumeSrvSlot / MYE_DFLD_VOL_SRV'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceVolumeSrvSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_SRV\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceVolumeCbSlot / MYE_DFLD_VOL_CB'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceVolumeCbSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_CB\s+(\d+)'
        }
    },
    # M96c: 地面の霧 (ground_fog.hlsli) の PS 用の束縛番号と板の積分の段数。食い違うと別のリソースを読む / 段数が合わない (絵は出る)
    @{
        label = 'kGroundFogSrvFlowSlot / MYE_GFOG_SRV_FLOW'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogSrvFlowSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_SRV_FLOW\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogSrvAuxSlot / MYE_GFOG_SRV_AUX'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogSrvAuxSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_SRV_AUX\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogSamplerSlot / MYE_GFOG_SAMPLER'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_SAMPLER\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogCbSlot / MYE_GFOG_CB'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogCbSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_CB\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogViewCbSlot / MYE_GFOG_VIEW_CB'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogViewCbSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_VIEW_CB\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogSteps / MYE_GFOG_STEPS'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogSteps\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_STEPS\s+(\d+)'
        }
    },
    # M96o: 地面の霧を照らす局所ライトの CB スロットと最大本数 (CB の大きさそのもの。食い違うと光が静かにずれる)
    @{
        label = 'kGroundFogLightCbSlot / MYE_GFOG_LIGHT_CB'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogLightCbSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_LIGHT_CB\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogMaxLights / MYE_GFOG_MAX_LIGHTS'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogMaxLights\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_MAX_LIGHTS\s+(\d+)'
        }
    },
    # M96k: 粒子の sim CS が場を読む束縛番号。食い違うと別のテクスチャ / CB を読む (粒子は動くが流れに乗らない)
    @{
        label = 'kParticleFieldFlowSrvSlot / MYE_PFLD_FLOW_SRV'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldFlowSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_PFLD_FLOW_SRV\s+(\d+)'
        }
    },
    @{
        label = 'kParticleFieldVolumeSrvSlot / MYE_PFLD_VOL_SRV'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldVolumeSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_PFLD_VOL_SRV\s+(\d+)'
        }
    },
    @{
        label = 'kParticleFieldLayerCbSlot / MYE_PFLD_LAYER_CB'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldLayerCbSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_PFLD_LAYER_CB\s+(\d+)'
        }
    },
    @{
        label = 'kParticleFieldVolumeCbSlot / MYE_PFLD_VOLUME_CB'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldVolumeCbSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_PFLD_VOLUME_CB\s+(\d+)'
        }
    },
    @{
        label = 'kParticleFieldSamplerSlot / MYE_PFLD_SAMPLER'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_PFLD_SAMPLER\s+(\d+)'
        }
    },
    @{
        label = 'kParticleFieldAuxSrvSlot / MYE_DFLD_SRV_AUX (particle_sim)'
        sites = @{
            'src\Engine\Engine\Particles\GpuParticleBackend.h' = 'constexpr\s+int\s+kParticleFieldAuxSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_sim.cs.hlsl' = '#\s*define\s+MYE_DFLD_SRV_AUX\s+(\d+)'
        }
    },
    # 霧のノイズ (M96 追補): 格子の周期・重ね数の上限・マップの束縛番号。食い違うと模様がタイルの継ぎ目で飛ぶ / 別のリソースを読む
    @{
        label = 'kDisturbanceNoisePeriod / MYE_DFLD_NOISE_PERIOD'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceNoise.h' = 'constexpr\s+int\s+kDisturbanceNoisePeriod\s*=\s*(\d+)'
            'assets\shaders\disturbance_noise.hlsli' = '#\s*define\s+MYE_DFLD_NOISE_PERIOD\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceNoiseMaxOctaves / MYE_DFLD_NOISE_MAX_OCTAVES'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceNoise.h' = 'constexpr\s+int\s+kDisturbanceNoiseMaxOctaves\s*=\s*(\d+)'
            'assets\shaders\disturbance_noise.hlsli' = '#\s*define\s+MYE_DFLD_NOISE_MAX_OCTAVES\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogSrvNoiseMapSlot / MYE_GFOG_SRV_NOISE_MAP'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogSrvNoiseMapSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_SRV_NOISE_MAP\s+(\d+)'
        }
    },
    @{
        label = 'kGroundFogNoiseSamplerSlot / MYE_GFOG_NOISE_SAMPLER'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceFieldPass.h' = 'constexpr\s+int\s+kGroundFogNoiseSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\ground_fog.hlsli' = '#\s*define\s+MYE_GFOG_NOISE_SAMPLER\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceVolumeSrvNoiseMapSlot / MYE_DFLD_VOL_SRV_NOISE_MAP'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceVolumeSrvNoiseMapSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_SRV_NOISE_MAP\s+(\d+)'
        }
    },
    @{
        label = 'kDisturbanceVolumeNoiseSamplerSlot / MYE_DFLD_VOL_NOISE_SAMPLER'
        sites = @{
            'src\Engine\Renderer\Passes\DisturbanceVolumePass.h' = 'constexpr\s+int\s+kDisturbanceVolumeNoiseSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\disturbance_volume.hlsli' = '#\s*define\s+MYE_DFLD_VOL_NOISE_SAMPLER\s+(\d+)'
        }
    },
    # M55a: ライト配列長は CB のレイアウトそのものなので、食い違うと「静かに壊れる」の典型
    # (RtPasses.cpp:40 の static_assert は C++ 内の 2 者しか見ていない)
    @{
        label = 'kMaxLights / MAX_LIGHTS / MYE_RT_MAX_LIGHTS'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kMaxLights\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'       = '#\s*define\s+MAX_LIGHTS\s+(\d+)'
            'assets\shaders\rt_common.hlsli'    = '#\s*define\s+MYE_RT_MAX_LIGHTS\s+(\d+)'
        }
    },
    # シェーディングモデルの番号は G-Buffer (position.w) と MaterialCB を通って GPU へ流れる。
    # 数と Forward 専用の境界が食い違うと、光パスが知らない番号を既定 GGX として静かに塗る
    @{
        label = 'kShadingModelCount / MYE_SHADING_COUNT'
        sites = @{
            'src\Engine\Renderer\Device\ShadingModel.h' = 'constexpr\s+int32_t\s+kShadingModelCount\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'             = '#\s*define\s+MYE_SHADING_COUNT\s+(\d+)'
        }
    },
    @{
        label = 'kFirstForwardOnlyShadingModel / MYE_SHADING_FIRST_FORWARD_ONLY'
        sites = @{
            'src\Engine\Renderer\Device\ShadingModel.h' = 'constexpr\s+int32_t\s+kFirstForwardOnlyShadingModel\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'             = '#\s*define\s+MYE_SHADING_FIRST_FORWARD_ONLY\s+(\d+)'
        }
    },
    @{
        # HLSL 側は #define ではなくローカル配列の宣言 (SampleShadowCSM の vps[3]) が
        # カスケード数の正体なので、配列長そのものを拾う。
        # ★限界: SampleShadowCSM は vp0/vp1/vp2 を個別引数で受けるので、カスケードを
        #   4 本にするときは引数の本数も増える。$constGroups は「1 ファイル 1 整数」しか
        #   比べられないのでそこまでは検査できない — 配列長の食い違い (= 一番静かに
        #   壊れる形) だけを止める。引数側は SampleShadowCSM のコメントで注意喚起する
        label = 'ShadowPass::kCascades / SampleShadowCSM vps[]'
        sites = @{
            'src\Engine\Renderer\Passes\ShadowPass.h' = 'static\s+constexpr\s+int\s+kCascades\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'      = 'float4x4\s+vps\[(\d+)\]'
        }
    },
    @{
        # M54c: シャドウアトラスのタイル数 = 定数バッファ内の配列長そのもの。
        # 食い違うと ShadowTile 配列の後ろが読めなくなる (= 静かに壊れる) 典型
        label = 'kMaxShadowTiles / MYE_MAX_SHADOW_TILES'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kMaxShadowTiles\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'       = '#\s*define\s+MYE_MAX_SHADOW_TILES\s+(\d+)'
        }
    },
    @{
        # M58c: 地形の CB スロット。地形パスは b0 (ホストパスの PerFrame) をそのまま読み、
        # 自分の値は b1-b3 を避けて b4 に置く (b1-b3 を張り替えると後段の透明描画が壊れる)。
        # C++ 側の定数と HLSL の register(b4) が食い違うと **CB が丸ごと 0 のまま描かれる**
        # (地形が真っ黒になる)
        # ★cbuffer の宣言は terrain_common.hlsli の 1 箇所 (deferred / forward の 2 本が
        #   同じ地表を出すための共有点) なので照合先も 1 本
        label = 'kTerrainObjectCbSlot / register(b4)'
        sites = @{
            'src\Engine\Renderer\Passes\TerrainPass.h'      = 'constexpr\s+uint32_t\s+kTerrainObjectCbSlot\s*=\s*(\d+)'
            'assets\shaders\terrain_common.hlsli'    = 'cbuffer\s+TerrainObject\s*:\s*register\(b(\d+)\)'
        }
    },
    # M58d: 地形パス専用の SRV スロット (t20 以降)。ホストのスロットとも他マイルストーンの
    # 予約席とも隣り合わない位置に逃がしてある。食い違うと**地形だけが真っ黒**になる
    # (テクスチャが張られていないスロットは 0 を返すため)
    @{
        label = 'kTerrainSplatSrvSlot / register(t20)'
        sites = @{
            'src\Engine\Renderer\Passes\TerrainPass.h'   = 'constexpr\s+uint32_t\s+kTerrainSplatSrvSlot\s*=\s*(\d+)'
            'assets\shaders\terrain_common.hlsli' = 'Texture2D\s+gTerrainSplat\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        label = 'kTerrainAlbedoSrvSlot / register(t21)'
        sites = @{
            'src\Engine\Renderer\Passes\TerrainPass.h'   = 'constexpr\s+uint32_t\s+kTerrainAlbedoSrvSlot\s*=\s*(\d+)'
            'assets\shaders\terrain_common.hlsli' = 'Texture2D\s+gTerrainAlbedo\[[^\]]*\]\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        label = 'kTerrainNormalSrvSlot / register(t25)'
        sites = @{
            'src\Engine\Renderer\Passes\TerrainPass.h'   = 'constexpr\s+uint32_t\s+kTerrainNormalSrvSlot\s*=\s*(\d+)'
            'assets\shaders\terrain_common.hlsli' = 'Texture2D\s+gTerrainNormal\[[^\]]*\]\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        # レイヤ数は CB の配列長そのもの。ずれると tint / tiling が丸ごと別の場所を指す
        label = 'kTerrainLayerCount / MYE_TERRAIN_LAYERS'
        sites = @{
            'src\Engine\Renderer\Passes\TerrainPass.h'   = 'constexpr\s+uint32_t\s+kTerrainLayerCount\s*=\s*(\d+)'
            'assets\shaders\terrain_common.hlsli' = '#\s*define\s+MYE_TERRAIN_LAYERS\s+(\d+)'
            'src\Engine\Engine\Asset\TerrainAsset.h' = 'constexpr\s+uint32_t\s+kMaxLayers\s*=\s*(\d+)'
        }
    },
    @{
        # M56c: HZB の縮小 CS のスレッドグループ辺長。C++ はディスパッチ数の切り上げに、
        # HLSL は numthreads に使う。食い違うと**画面の右端・下端だけ**が縮小されずに
        # 前フレームの値が残る (絵は普通に出てしまう)
        label = 'kHzbThreadGroupSize / MYE_HZB_TG'
        sites = @{
            'src\Engine\Renderer\Passes\HzbPass.h'     = 'constexpr\s+int\s+kHzbThreadGroupSize\s*=\s*(\d+)'
            'assets\shaders\hzb_reduce.cs.hlsl' = '#\s*define\s+MYE_HZB_TG\s+(\d+)'
        }
    }
    @{
        # GPU オクルージョンの判定 CS の定数。スレッドグループ辺長 (prefix sum の配列長でもある)・
        # 深度の甘さ・矩形の余白が C++ の CPU 鏡と食い違うと、selftest は通るのに GPU だけが
        # 別の判定をする (隠れていない物を落とす = 描画の欠け)
        label = 'occlusion::kThreadGroupSize / MYE_OCC_TG'
        sites = @{
            'src\Engine\Renderer\Passes\OcclusionMath.h' = 'constexpr\s+int\s+kThreadGroupSize\s*=\s*(\d+)'
            'assets\shaders\occlusion_cull.cs.hlsl'      = '#\s*define\s+MYE_OCC_TG\s+(\d+)'
        }
    },
    @{
        label = 'occlusion::kDepthBiasSteps / MYE_OCC_BIAS_STEPS'
        sites = @{
            'src\Engine\Renderer\Passes\OcclusionMath.h' = 'constexpr\s+int\s+kDepthBiasSteps\s*=\s*(\d+)'
            'assets\shaders\occlusion_cull.cs.hlsl'      = '#\s*define\s+MYE_OCC_BIAS_STEPS\s+(\d+)'
        }
    },
    @{
        label = 'occlusion::kRectMarginPx / MYE_OCC_MARGIN_PX'
        sites = @{
            'src\Engine\Renderer\Passes\OcclusionMath.h' = 'constexpr\s+int\s+kRectMarginPx\s*=\s*(\d+)'
            'assets\shaders\occlusion_cull.cs.hlsl'      = '#\s*define\s+MYE_OCC_MARGIN_PX\s+(\d+)'
        }
    },
    @{
        # M56d: SSR の光線 1 本あたりの最大反復回数。C++ 側は SsrSelfTest が上限の妥当性を
        # 見るためだけに持っているが、食い違うと **HLSL 側だけが本当の予算**になり、
        # 「反射が途中で切れる」形でしか現れない (絵は普通に出る) ので機械照合しておく
        label = 'kSsrMaxSteps / MYE_SSR_MAX_STEPS'
        sites = @{
            'src\Engine\Renderer\Passes\SsrPass.h' = 'constexpr\s+int\s+kSsrMaxSteps\s*=\s*(\d+)'
            'assets\shaders\ssr_trace.hlsl'  = '#\s*define\s+MYE_SSR_MAX_STEPS\s+(\d+)'
        }
    }
    @{
        # M56f: 反射プローブの最大数 = 定数バッファ内の配列長そのもの。**光パス
        # (deferred_light) と SSR (ssr_trace) の 2 本が同じ配列を持つ**ので、C++ と
        # 食い違うと CB のレイアウトごとずれる (絵は普通に出る)
        label = 'kMaxReflectionProbes / MYE_MAX_REFLECTION_PROBES'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kMaxReflectionProbes\s*=\s*(\d+)'
            'assets\shaders\common.hlsli'       = '#\s*define\s+MYE_MAX_REFLECTION_PROBES\s+(\d+)'
        }
    },
    @{
        # M57a: フロクセル CS のスレッドグループ (XY)。C++ 側はこの値でディスパッチの
        # グループ数を切り上げ計算し、HLSL 側は numthreads に使う。食い違うと
        # **グリッドの一部が書かれないまま残り、前フレームの残骸を積分する** —
        # 絵は出るのにフォグだけがちらつくという、目で追いにくい壊れ方をする
        label = 'froxel::kGroupSize / MYE_FROXEL_GROUP'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'   = 'constexpr\s+int\s+kGroupSize\s*=\s*(\d+)'
            # HLSL 側の正本は froxel_common.hlsli 1 本 (clear / inject / temporal /
            # integrate の 4 本が同じ割り方を要求する。各 .cs.hlsl は #define を持たない)
            'assets\shaders\froxel_common.hlsli'  = '#\s*define\s+MYE_FROXEL_GROUP\s+(\d+)'
        }
    },
    @{
        # M65e: 音響の残光ボリュームの SRV スロット (Deferred 光パス)。
        # ★レジスタ番号が食い違うと別のテクスチャを読んで絵が変わるだけなので、
        #   ビルドでもテストでも捕まらない。
        # ★HLSL 側は register(t13) を直書きせず #define 1 個から連結で組む
        #   (MYE_ACOUSTIC_REG)。同じファイルの中で define と register が食い違う
        #   余地を消してあるので、照合先は define だけでよい
        label = 'acoustic::kGlowSrvSlot / MYE_ACOUSTIC_SRV_SLOT'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kGlowSrvSlot\s*=\s*(\d+)'
            'assets\shaders\acoustic_common.hlsli' = '#\s*define\s+MYE_ACOUSTIC_SRV_SLOT\s+(\d+)'
        }
    },
    @{
        # M65e: 同じく Forward 系の SRV スロット。★こちらは**本数が 7 -> 8 に増える**ぶん
        # 危険で、張る側と剥がす側の 4 箇所 (ForwardPath x2 / DeferredPath の透明後段 x2) を
        # 揃え損ねると「透明メッシュだけ残光が残る」形で次フレームまで生き残る
        # (M57e が t7 で 3 回踏んだ罠と同型)
        label = 'acoustic::kGlowForwardSrvSlot / MYE_ACOUSTIC_FWD_SRV_SLOT'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kGlowForwardSrvSlot\s*=\s*(\d+)'
            'assets\shaders\acoustic_common.hlsli' = '#\s*define\s+MYE_ACOUSTIC_FWD_SRV_SLOT\s+(\d+)'
        }
    },
    @{
        # 2026-09-12「描画だけ円」: 見通しビットの 3D テクスチャ。Deferred は t16 (本数 16 -> 17)
        label = 'acoustic::kFrontSrvSlot / MYE_ACOUSTIC_FRONT_SRV_SLOT'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kFrontSrvSlot\s*=\s*(\d+)'
            'assets\shaders\acoustic_common.hlsli' = '#\s*define\s+MYE_ACOUSTIC_FRONT_SRV_SLOT\s+(\d+)'
        }
    },
    @{
        # 同じく Forward 系 (t9、本数 8 -> 9。ForwardPath + DeferredPath の透明後段)
        label = 'acoustic::kFrontForwardSrvSlot / MYE_ACOUSTIC_FRONT_FWD_SRV_SLOT'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kFrontForwardSrvSlot\s*=\s*(\d+)'
            'assets\shaders\acoustic_common.hlsli' = '#\s*define\s+MYE_ACOUSTIC_FRONT_FWD_SRV_SLOT\s+(\d+)'
        }
    },
    @{
        # 波スロット数 (CB の配列長)。C++ は RenderView::kAcousticWaveSlots、HLSL は MYE_ACOUSTIC_WAVE_SLOTS
        label = 'RenderView::kAcousticWaveSlots / MYE_ACOUSTIC_WAVE_SLOTS'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kAcousticWaveSlots\s*=\s*(\d+)'
            'assets\shaders\acoustic_common.hlsli' = '#\s*define\s+MYE_ACOUSTIC_WAVE_SLOTS\s+(\d+)'
        }
    },
    @{
        # M57c: フロクセルのジッタ列の周期。C++ が実際にジッタ値を計算して CB へ載せるので
        # HLSL 側には出てこないが、**カメラジッタ (TAA) の周期と同じ長さ**でなければ
        # 「1 巡」が最小公倍数まで伸びて、決定的撮影で撮った 2 枚がどちらも収束前の
        # 別状態になる。両者は別ヘッダに住んでいるので機械照合しておく
        label = 'froxel::kJitterSequenceLength / camerajitter::kSequenceLength'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+uint32_t\s+kJitterSequenceLength\s*=\s*(\d+)'
            'src\Engine\Renderer\PostFx\PostFxMath.h'  = 'constexpr\s+uint32_t\s+kSequenceLength\s*=\s*(\d+)'
        }
    },
    @{
        # M57d: Deferred 光パスがフロクセルの積分結果を読む SRV スロット (統合契約 予約 2 の t15)。
        # C++ 側は gbSrvs[] の**位置**でしか表現されないので、static_assert で定数へ結び直し
        # てある (DeferredPath.cpp)。ここが HLSL の register(t15) と食い違うと
        # **霧が丸ごと 0 になるだけ** (張られていないスロットは 0)。
        # ★光パスの隣の席は t13 = 音響の残光 (kGlowSrvSlot、上のグループ)、t14 = 反射プローブ、
        #   t16 = 見通しビット (kFrontSrvSlot)。番号を詰めないこと
        label = 'froxel::kSrvSlot / deferred_light register(t15)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kSrvSlot\s*=\s*(\d+)'
            'assets\shaders\deferred_light.hlsl' = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        # M57e: Forward 系がフロクセルの積分結果を読む SRV スロット (統合契約 予約 2 の t7)。
        # **同じ番号を要求するファイルが 5 つ**ある — forward_lit / _instanced / _skinned /
        # _terrain の 4 本と、スカイボックス (ホストが張った t7 をそのまま読む)。
        # C++ 側は frameSrvs[] / fwdSrvs[] の**位置**でしか表現されないので static_assert で
        # 定数へ結び直してある (ForwardPath.cpp / DeferredPath.cpp)。食い違うと
        # **その 1 本だけ霧が 0 になる** = 半透明だけ霧が抜ける、という形で静かに壊れる
        label = 'froxel::kForwardSrvSlot / forward_* + skybox register(t7)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'          = 'constexpr\s+int\s+kForwardSrvSlot\s*=\s*(\d+)'
            'assets\shaders\forward_lit.hlsl'            = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\forward_lit_instanced.hlsl'  = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\forward_skinned.hlsl'        = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\forward_terrain.hlsl'        = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\skybox.hlsl'                 = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\skybox_cubemap.hlsl'         = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\skybox_panoramic.hlsl'       = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
            'assets\shaders\forward_background_fog.hlsl' = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        # M57e: パーティクル PS のフロクセルスロット。t0=インスタンス / t1=テクスチャ /
        # t2=深度 の次。CPU バックエンドの PSSetShaderResources と食い違うと
        # **粒子だけ霧が 0** (加算合成なので「粒子が浮く」形で出る)
        label = 'froxel::kParticleSrvSlot / particle_render register(t3)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kParticleSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render.hlsl'    = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        # M57追補: **GPU** パーティクル PS のフロクセルスロット。CPU 版 (t3) と番号が違う —
        # GPU 版は t3 をフリップブックテクスチャが占有しているので t4。
        # 食い違うと **GPU 粒子だけ霧が 0** になる
        # (張られていないスロットは 0 を返す)。CPU 版と揃っていないのは意図的なので、
        # 「番号が違う = バグ」と早合点して片方を書き換えないこと
        label = 'froxel::kGpuParticleSrvSlot / particle_render_gpu register(t4)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'        = 'constexpr\s+int\s+kGpuParticleSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render_gpu.hlsl'  = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
        }
    },
    @{
        # M57追補: VFX (Sprite / Trail / TextMesh) PS のフロクセルスロット。
        # vfx_sprite.hlsl は t0 (自前テクスチャ) しか使わないので t1。食い違うと
        # **VFX だけ霧が 0** になる
        label = 'froxel::kVfxSrvSlot / vfx_sprite register(t1)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h' = 'constexpr\s+int\s+kVfxSrvSlot\s*=\s*(\d+)'
            'assets\shaders\vfx_sprite.hlsl'    = 'Texture3D\s+gFroxelVolume\s*:\s*register\(t(\d+)\)'
        }
    },
    # M42追補: GPU alpha ソートのブロック長とスレッド数。C++ 側はパス表 (どのパスを何グループ
    # 起動するか) の計算に、HLSL 側は groupshared 配列長と numthreads に同じ値を使う。
    # 食い違うと **ソートが途中までしか効かない** (絵が微妙に乱れるだけ)。
    # ★ブロック長は LDS 消費に直結する (uint 2 本 x 2048 = 16KB)。cs_5_0 の上限は 32KB
    @{
        label = 'kParticleSortBlock / MYE_PARTICLE_SORT_BLOCK'
        sites = @{
            'src\Engine\Engine\Particles\ParticleCurves.h' = 'kParticleSortBlock\s*=\s*(\d+)'
            'assets\shaders\particle_sort_common.hlsli'    = '#\s*define\s+MYE_PARTICLE_SORT_BLOCK\s+(\d+)'
        }
    },
    @{
        label = 'kParticleSortThreads / MYE_PARTICLE_SORT_THREADS'
        sites = @{
            'src\Engine\Engine\Particles\ParticleCurves.h' = 'kParticleSortThreads\s*=\s*(\d+)'
            'assets\shaders\particle_sort_common.hlsli'    = '#\s*define\s+MYE_PARTICLE_SORT_THREADS\s+(\d+)'
        }
    },
    @{
        label = 'kParticleSortMergeThreads / MYE_PARTICLE_SORT_MERGE_THREADS'
        sites = @{
            'src\Engine\Engine\Particles\ParticleCurves.h' = 'kParticleSortMergeThreads\s*=\s*(\d+)'
            'assets\shaders\particle_sort_common.hlsli'    = '#\s*define\s+MYE_PARTICLE_SORT_MERGE_THREADS\s+(\d+)'
        }
    },
    # ---- M63d: パーティクルのライティングのスロット ----
    # particle_light.hlsli は **register 宣言を持つ .hlsli** で、番号は include する側が
    # マクロで渡す (CPU 版と GPU 版で空きが違うため)。C++ 側は張る場所として同じ番号を
    # 使うので、食い違うと「CB が全 0 のまま = 粒子が真っ黒」「CSM が別のテクスチャ =
    # 影が出鱈目な位置」になる。
    # ★1 グループ = 1 整数なので、CPU 版と GPU 版は別グループに分けてある
    #   (両者は別シェーダでバインド空間を共有せず、番号が違うのが正しい)。
    @{
        label = 'particlelight::kCpuLightCbSlot / MYE_PARTICLE_LIGHT_SLOT_CB (CPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kCpuLightCbSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render.hlsl'    = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_CB\s+b(\d+)'
        }
    },
    @{
        label = 'particlelight::kGpuLightCbSlot / MYE_PARTICLE_LIGHT_SLOT_CB (GPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'        = 'constexpr\s+int\s+kGpuLightCbSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render_gpu.hlsl'  = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_CB\s+b(\d+)'
        }
    },
    @{
        label = 'particlelight::kCpuShadowSrvSlot / MYE_PARTICLE_LIGHT_SLOT_CSM (CPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kCpuShadowSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render.hlsl'    = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_CSM\s+t(\d+)'
        }
    },
    @{
        label = 'particlelight::kGpuShadowSrvSlot / MYE_PARTICLE_LIGHT_SLOT_CSM (GPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'        = 'constexpr\s+int\s+kGpuShadowSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render_gpu.hlsl'  = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_CSM\s+t(\d+)'
        }
    },
    @{
        label = 'particlelight::kCpuIrradianceSrvSlot / MYE_PARTICLE_LIGHT_SLOT_IRR (CPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'      = 'constexpr\s+int\s+kCpuIrradianceSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render.hlsl'    = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_IRR\s+t(\d+)'
        }
    },
    @{
        label = 'particlelight::kGpuIrradianceSrvSlot / MYE_PARTICLE_LIGHT_SLOT_IRR (GPU)'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'        = 'constexpr\s+int\s+kGpuIrradianceSrvSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render_gpu.hlsl'  = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_IRR\s+t(\d+)'
        }
    },
    @{
        # 比較サンプラだけは CPU / GPU とも s1 = 3 サイトを 1 グループで見られる
        label = 'particlelight::kShadowSamplerSlot / MYE_PARTICLE_LIGHT_SLOT_SAMP'
        sites = @{
            'src\Engine\Renderer\Pipeline\RenderTypes.h'        = 'constexpr\s+int\s+kShadowSamplerSlot\s*=\s*(\d+)'
            'assets\shaders\particle_render.hlsl'      = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_SAMP\s+s(\d+)'
            'assets\shaders\particle_render_gpu.hlsl'  = '#\s*define\s+MYE_PARTICLE_LIGHT_SLOT_SAMP\s+s(\d+)'
        }
    }
    @{
        # M66a: Collab の proto 版。**C++ (Editor.exe) と Rust (MyeCollab.dll) は
        # 別々にビルドされて別々に配られる**ので、食い違いは「DLL は読めるのに応答の
        # 形だけ違う」= 最も気付きにくい壊れ方をする。C ABI の 6 関数を増減させたら
        # 両方の定数を同時に上げること (片方だけだとここで止まる)。
        # ★このグループだけ照合先が .rs = HLSL ではない (rule 9 のメッセージ文言は
        #   "across C++ and HLSL" のままだが、比較しているのは整数 1 個で同じ)
        label = 'kCollabProtoVersion / PROTO_VERSION'
        sites = @{
            'src\Editor\SourceControl\CollabProtocol.h' = 'constexpr\s+int\s+kCollabProtoVersion\s*=\s*(\d+)'
            'tools\collab\src\protocol.rs'              = 'pub\s+const\s+PROTO_VERSION\s*:\s*u32\s*=\s*(\d+)'
        }
    }
    # M76c: Deep-Modal の共有定数。学習 (Python、tools\deepmodal) とランタイム (C++、
    # ModalTypes.h) が同じボクセル/特徴マップ形状を前提にしている — 食い違うと
    # 「.dmnet は読めるのに BuildModes が配列の外を読む」という静かな壊れ方をする。
    # ★このグループも照合先が .py = HLSL ではない (kCollabProtoVersion と同型)
    @{
        label = 'kModalVoxelN / VOXEL_N'
        sites = @{
            'src\Engine\Engine\Modal\ModalTypes.h' = 'constexpr\s+int\s+kModalVoxelN\s*=\s*(\d+)'
            'tools\deepmodal\layout.py'            = 'VOXEL_N\s*=\s*(\d+)'
        }
    }
    @{
        label = 'kModalMapN / MAP_N'
        sites = @{
            'src\Engine\Engine\Modal\ModalTypes.h' = 'constexpr\s+int\s+kModalMapN\s*=\s*(\d+)'
            'tools\deepmodal\layout.py'            = 'MAP_N\s*=\s*(\d+)'
        }
    }
    @{
        label = 'kModalBands / MEL_BANDS'
        sites = @{
            'src\Engine\Engine\Modal\ModalTypes.h' = 'constexpr\s+int\s+kModalBands\s*=\s*(\d+)'
            'tools\deepmodal\layout.py'            = 'MEL_BANDS\s*=\s*(\d+)'
        }
    }
    @{
        label = 'kModalChannels / CHANNELS'
        sites = @{
            'src\Engine\Engine\Modal\ModalTypes.h' = 'constexpr\s+int\s+kModalChannels\s*=\s*(\d+)'
            'tools\deepmodal\layout.py'            = 'CHANNELS\s*=\s*(\d+)'
        }
    }
    # 食い違うと hello が proto_mismatch になり、MCP の変更追跡の道具と Editor の追跡が全部使えなくなる
    @{
        label = 'PROTO_VERSION (track) / PROTO_VERSION (mcp) / kTrackProtoVersion (Editor)'
        sites = @{
            'tools\track\src\protocol.rs'   = 'pub\s+const\s+PROTO_VERSION\s*:\s*u32\s*=\s*(\d+)'
            'tools\mcp\src\track_client.rs' = 'pub\s+const\s+PROTO_VERSION\s*:\s*u32\s*=\s*(\d+)'
            'src\Editor\ChangeTracking\TrackProtocol.h' = 'constexpr\s+int\s+kTrackProtoVersion\s*=\s*(\d+)'
        }
    }
    # M76e2 (sub-09) 持ち越し: export.py の `paramCount <= MAX_PARAM_COUNT` assert と
    # LoadDmNet の予算検査が「同じ約束」を C++/Python の 2 箇所に持っている。食い違うと
    # 「Python が通した .dmnet を C++ が拒否する」型の静かな破綻になる (DmNet.h のコメント参照)。
    # ★桁区切り (C++ の `'`、Python の `_`) を含むので、下の値抽出で取り除いてから int 化する
    @{
        label = 'kDmNetMaxParamCount / MAX_PARAM_COUNT'
        sites = @{
            'src\Engine\Engine\Modal\DmNet.h' = "constexpr\s+uint32_t\s+kDmNetMaxParamCount\s*=\s*([\d']+)u?"
            'tools\deepmodal\model.py'        = 'MAX_PARAM_COUNT\s*=\s*([\d_]+)'
        }
    }
)
foreach ($g in $constGroups) {
    $values = @{}
    foreach ($rel in $g.sites.Keys) {
        $path = Join-Path $repo $rel
        if (-not (Test-Path $path)) {
            Write-Host "ERROR [rule 9] missing file: $rel"
            $errors++
            continue
        }
        $hit = Select-String -Path $path -Pattern $g.sites[$rel] | Select-Object -First 1
        if (-not $hit) {
            Write-Host "ERROR [rule 9] ${rel}: $($g.label) definition not found"
            $errors++
            continue
        }
        # 桁区切り (C++ の `'1000` / Python の `1_000`) を取り除いてから整数化する
        # (このグループ以外は元々数字だけを拾う正規表現なので no-op)
        $raw = $hit.Matches[0].Groups[1].Value -replace "['_]", ''
        $values[$rel] = [int]$raw
    }
    if ($values.Count -eq $g.sites.Count -and ($values.Values | Select-Object -Unique).Count -ne 1) {
        foreach ($rel in $values.Keys) { Write-Host "ERROR [rule 9] ${rel}: $($values[$rel])" }
        Write-Host "ERROR [rule 9] $($g.label) must match across C++ and HLSL"
        $errors++
    }
}

# 規則 10: ローカライズ (M47)
# 10-a  Tr() を printf 系の**唯一の引数**として渡さない
#       ImGui::Text 系 / SetTooltip は printf。可変引数が無いのに訳文へ % が入ると
#       未定義動作になる。TextUnformatted(Tr(x)) か Text("%s", Tr(x)) を使うこと。
#       可変引数を伴う Text(Tr(x), a, b) は「訳文自体が書式」の正当な用法なので許す
#       — 指定子の並びは 10-b が en/ja 一致を機械検査している
# 10-b  LocalizationTable.inl の en/ja が整合していること
#       - どちらも非空
#       - "###" を含む行は "###" 以降 (= ImGui の ID) が完全一致
#       - 変換指定子の並びが一致 (MSVC printf は "%1$s" 形式に非対応で語順を変えられない)
#       - "###" の右辺がテーブル内で一意 (ウィンドウ ID の衝突防止)
# 注: 日本語を含む行を読むので Select-String は使わない
#     (Windows PowerShell 5.1 は BOM 無しファイルを ANSI として読み、マッチが不発になる)
$trOnly = '(::)?(mye::)?Tr\s*\(\s*(::)?(mye::)?StrId::\w+\s*\)\s*\)'
# ★要素ごとの括弧は必須。PowerShell は `,` が `+` より強く、括弧が無いと 2 要素が 1 本の文字列へ
#   潰れて、どの行にも当たらない正規表現になる (M47b から実際にそうなっていた)
$trFmtPatterns = @(
    ('ImGui::(?:Text|TextDisabled|TextWrapped|BulletText|LabelText|SetTooltip|SetItemTooltip)\s*\(\s*' + $trOnly),
    ('ImGui::TextColored\s*\([^,]+,\s*' + $trOnly)
)
# ログのマクロも printf。ImGui と違って書式を通さない版が無いので "%s" で渡す
$trLogPattern = 'MYE_LOG_\w+\s*\(\s*' + $trOnly
foreach ($f in Get-Sources) {
    foreach ($p in $trFmtPatterns) {
        Test-CodeLines $f $p 'rule 10' 'Tr() alone as a printf format - use TextUnformatted(Tr(x)) or Text("%s", Tr(x))'
    }
    Test-CodeLines $f $trLogPattern 'rule 10' 'Tr() alone as a printf format - use MYE_LOG_X("%s", Tr(x))'
}

$tablePath = Join-Path $repo 'src\Engine\Core\Localization\LocalizationTable.inl'
if (-not (Test-Path $tablePath)) {
    Write-Host "ERROR [rule 10] missing file: src\Engine\Core\Localization\LocalizationTable.inl"
    $errors++
} else {
    $seenIds = @{}
    # 1 エントリが複数行にまたがることがあり、隣接文字列リテラルの連結も使うので
    # 全文に対してマッチする。行番号は先頭からの改行数で求める
    $content = [System.IO.File]::ReadAllText($tablePath)
    $strSeq = '"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*'
    $entryRe = 'MYE_STR\(\s*(\w+)\s*,\s*(' + $strSeq + ')\s*,\s*(' + $strSeq + ')\s*\)'
    $found = [regex]::Matches($content, $entryRe)
    $declared = [regex]::Matches($content, '(?m)^\s*MYE_STR\(').Count
    if ($found.Count -ne $declared) {
        Write-Host "ERROR [rule 10] ${tablePath}: $declared MYE_STR line(s) but only $($found.Count) parsed - malformed entry"
        $errors++
    }
    # 隣接文字列リテラルを 1 本に畳む ("a" "b" -> ab)
    function Join-Literals([string]$seq) {
        ([regex]::Matches($seq, '"((?:[^"\\]|\\.)*)"') | ForEach-Object { $_.Groups[1].Value }) -join ''
    }
    foreach ($m in $found) {
        $lineNo = ($content.Substring(0, $m.Index) -split "`n").Count
        $id = $m.Groups[1].Value
        $en = Join-Literals $m.Groups[2].Value
        $ja = Join-Literals $m.Groups[3].Value

        if ($en -eq '' -or $ja -eq '') {
            Write-Host "ERROR [rule 10] ${tablePath}:${lineNo}: ${id}: empty string"
            $errors++
        }
        $enId = if ($en -match '###(.*)$') { $Matches[1] } else { '' }
        $jaId = if ($ja -match '###(.*)$') { $Matches[1] } else { '' }
        if ($enId -ne $jaId) {
            Write-Host "ERROR [rule 10] ${tablePath}:${lineNo}: ${id}: ### id differs ('$enId' vs '$jaId')"
            $errors++
        }
        if ($enId -ne '') {
            if ($seenIds.ContainsKey($enId)) {
                Write-Host "ERROR [rule 10] ${tablePath}:${lineNo}: ${id}: duplicate ### id '$enId' (also $($seenIds[$enId]))"
                $errors++
            } else {
                $seenIds[$enId] = $id
            }
        }
        # 変換指定子 ("%%" はリテラルなので除外) の並びを比較
        $specRe = '%(?!%)[-+ #0-9.*]*(?:hh|h|ll|l|z|j|t|L|I32|I64|I)?[a-zA-Z]'
        $enSpecs = ([regex]::Matches($en, $specRe) | ForEach-Object { $_.Value }) -join ','
        $jaSpecs = ([regex]::Matches($ja, $specRe) | ForEach-Object { $_.Value }) -join ','
        if ($enSpecs -ne $jaSpecs) {
            Write-Host "ERROR [rule 10] ${tablePath}:${lineNo}: ${id}: format specifiers differ ('$enSpecs' vs '$jaSpecs')"
            $errors++
        }
    }
}

# 規則 11: ABI ミラーの機械照合 (M51h)
# Interop.cs は EngineAPI.h の**位置ベース**ミラー — 順序・件数・名前・引数個数がズレると
# 全スロットが静かに別関数を指す。実行時には Bootstrap.Initialize が表の version と
# Interop.cs の kExpectedApiVersion を照合する (M93a) が、それは「古い MyeScripting.dll を
# 載せた」事故を捕まえるためのもので、ソースの食い違いはここで止める。
# 11-a  EngineAPI.h (MyeEngineApi) と Interop.cs (MyeEngineApi) のスロット列が
#       順序・件数・名前とも完全一致
# 11-b  各スロットの引数個数一致 (C++ の仮引数数 == C# の delegate* 型リスト数 - 1 (戻り値))
# 11-c  MYE_API_VERSION とスロット数の対応が下表と一致 — スロットを足すときは
#       version の bump とこの表の更新を**同時に**行うこと (どちらか片方だとここで止まる)
# 11-d  EngineApiTable.cpp が全スロットに `out.<Name> =` で実装を充填している
# 11-e  Interop.cs の kExpectedApiVersion (実行時照合の前提値、M93a) が MYE_API_VERSION と一致
$apiVersionSlots = @{ 11 = 73; 12 = 87; 13 = 94; 14 = 102; 15 = 104; 16 = 110; 17 = 111; 18 = 112; 19 = 114; 20 = 118; 21 = 125; 22 = 126; 23 = 131; 24 = 139; 25 = 144; 26 = 151; 27 = 158; 28 = 164; 29 = 174; 30 = 178; 31 = 188; 32 = 193; 33 = 194; 34 = 200; 35 = 202; 36 = 203; 37 = 209; 38 = 212 }
$apiHeaderPath = Join-Path $repo 'src\Shared\EngineAPI.h'
$interopPath = Join-Path $repo 'src\Scripting\Interop.cs'
$apiTablePath = Join-Path $repo 'src\Engine\Engine\Script\EngineApiTable.cpp'
if (-not (Test-Path $apiHeaderPath) -or -not (Test-Path $interopPath) -or -not (Test-Path $apiTablePath)) {
    Write-Host "ERROR [rule 11] missing EngineAPI.h / Interop.cs / EngineApiTable.cpp"
    $errors++
} else {
    $apiText = [System.IO.File]::ReadAllText($apiHeaderPath)
    $csText = [System.IO.File]::ReadAllText($interopPath)

    # C++ 側: struct MyeEngineApi { ... } の関数ポインタメンバを宣言順に抽出
    $cppSlots = @()
    $structMatch = [regex]::Match($apiText, 'struct\s+MyeEngineApi\s*\{(.*?)\n\};', 'Singleline')
    if (-not $structMatch.Success) {
        Write-Host "ERROR [rule 11] EngineAPI.h: struct MyeEngineApi not found"
        $errors++
    } else {
        foreach ($m in [regex]::Matches($structMatch.Groups[1].Value,
                                        '\(\s*\*\s*(\w+)\s*\)\s*\(([^;]*?)\)\s*;', 'Singleline')) {
            $params = $m.Groups[2].Value.Trim()
            $argc = if ($params -eq '' -or $params -eq 'void') { 0 } else { ($params -split ',').Count }
            $cppSlots += [pscustomobject]@{ Name = $m.Groups[1].Value; Args = $argc }
        }
    }

    # C# 側: internal unsafe struct MyeEngineApi { ... } の delegate* フィールドを宣言順に抽出
    $csSlots = @()
    $csStruct = [regex]::Match($csText, 'struct\s+MyeEngineApi\s*\{(.*?)\n    \}', 'Singleline')
    if (-not $csStruct.Success) {
        Write-Host "ERROR [rule 11] Interop.cs: struct MyeEngineApi not found"
        $errors++
    } else {
        foreach ($m in [regex]::Matches($csStruct.Groups[1].Value,
                                        'delegate\*\s*unmanaged<(.*?)>\s*(\w+)\s*;', 'Singleline')) {
            # 型リストは <引数..., 戻り値> — 引数個数はリスト数 - 1
            $types = ($m.Groups[1].Value -split ',').Count
            $csSlots += [pscustomobject]@{ Name = $m.Groups[2].Value; Args = $types - 1 }
        }
    }

    # 検査器自体の防御: 構造体は見つかったのにスロット 0 件 = 抽出正規表現の腐り。
    # 黙って素通りさせない (このガードが無いと将来の書式変更で検査が空になる)
    if ($structMatch.Success -and $cppSlots.Count -eq 0) {
        Write-Host "ERROR [rule 11] EngineAPI.h: parsed 0 slots - checker regex is stale"
        $errors++
    }
    if ($csStruct.Success -and $csSlots.Count -eq 0) {
        Write-Host "ERROR [rule 11] Interop.cs: parsed 0 slots - checker regex is stale"
        $errors++
    }
    if ($cppSlots.Count -gt 0 -and $csSlots.Count -gt 0) {
        if ($cppSlots.Count -ne $csSlots.Count) {
            Write-Host "ERROR [rule 11] slot count differs: EngineAPI.h=$($cppSlots.Count) Interop.cs=$($csSlots.Count)"
            $errors++
        }
        $n = [Math]::Min($cppSlots.Count, $csSlots.Count)
        for ($i = 0; $i -lt $n; $i++) {
            if ($cppSlots[$i].Name -ne $csSlots[$i].Name) {
                Write-Host "ERROR [rule 11] slot #$($i + 1) name differs: EngineAPI.h='$($cppSlots[$i].Name)' Interop.cs='$($csSlots[$i].Name)'"
                $errors++
                break # 1 個ズレると以降は全部ズレる — 先頭の乖離だけ報告する
            }
            if ($cppSlots[$i].Args -ne $csSlots[$i].Args) {
                Write-Host "ERROR [rule 11] slot '$($cppSlots[$i].Name)': arg count differs (C++=$($cppSlots[$i].Args) C#=$($csSlots[$i].Args))"
                $errors++
            }
        }

        # 11-c: version ⇄ スロット数の同時性
        $verMatch = [regex]::Match($apiText, '#define\s+MYE_API_VERSION\s+(\d+)u')
        if (-not $verMatch.Success) {
            Write-Host "ERROR [rule 11] EngineAPI.h: MYE_API_VERSION not found"
            $errors++
        } else {
            $ver = [int]$verMatch.Groups[1].Value
            if (-not $apiVersionSlots.ContainsKey($ver)) {
                Write-Host "ERROR [rule 11] MYE_API_VERSION=$ver is not in the checker's version table - add it together with the bump"
                $errors++
            } elseif ($apiVersionSlots[$ver] -ne $cppSlots.Count) {
                Write-Host "ERROR [rule 11] MYE_API_VERSION=$ver expects $($apiVersionSlots[$ver]) slots but EngineAPI.h has $($cppSlots.Count) - bump the version and this table together"
                $errors++
            }
            # 11-e: C# 側の実行時照合の前提値。無ければ照合そのものが消えたことになるのでエラー
            $csVerMatch = [regex]::Match($csText, 'kExpectedApiVersion\s*=\s*(\d+)u?\s*;')
            if (-not $csVerMatch.Success) {
                Write-Host "ERROR [rule 11-e] Interop.cs: kExpectedApiVersion not found (Bootstrap's runtime ABI check needs it)"
                $errors++
            } elseif ([int]$csVerMatch.Groups[1].Value -ne $ver) {
                Write-Host "ERROR [rule 11-e] Interop.cs kExpectedApiVersion=$($csVerMatch.Groups[1].Value) but EngineAPI.h MYE_API_VERSION=$ver - bump both together"
                $errors++
            }
        }

        # 11-d: EngineApiTable.cpp が全スロットを充填している
        $tableText = [System.IO.File]::ReadAllText($apiTablePath)
        foreach ($s in $cppSlots) {
            if ($tableText -notmatch ('out\.' + [regex]::Escape($s.Name) + '\s*=')) {
                Write-Host "ERROR [rule 11] EngineApiTable.cpp: slot '$($s.Name)' is never assigned (out.$($s.Name) = ...)"
                $errors++
            }
        }
    }
}

# 規則 12: Source control (M66) は Editor 層に閉じ込める
# エディタの git 連携は **sim に 1 バイトも触らない**ことが存在条件 (spec §4.4)。
# Engine / Runtime / GameLogic / Shared から SourceControl/ を include した瞬間、
# 「ワールドハッシュに関係しない」という主張が崩れ、replay_verify では**捕まらない**
# (割れるのは「エディタで git を触ったとき」だけなので再現条件が残らない)。
# 静的に見えるのは include だけなので、そこを機械検査する
$scmDirs = @('src\Engine', 'src\Runtime', 'src\GameLogic', 'src\Shared')
foreach ($d in $scmDirs) {
    $full = Join-Path $repo $d
    if (-not (Test-Path $full)) {
        Write-Host "ERROR [rule 12] missing directory: $d"
        $errors++
        continue
    }
    $files = Get-ChildItem -Recurse -File $full | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' }
    foreach ($f in $files) {
        $lineNo = 0
        foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
            $lineNo++
            if ($line -match '^\s*#\s*include\s*[<"][^>"]*SourceControl[\\/]') {
                Write-Host "ERROR [rule 12] $($f.FullName):${lineNo}: source control must stay in the Editor layer"
                $errors++
            }
        }
    }
}

# 規則 13: sim 側とネット/ホスティングの依存方向 (M81、DD §3「機械的に見張る」)
# sim が実時間・受信順・SDK コールバック由来の値を読むと、サーバ実機の .rep を別 PC で再生しても
# 同じハッシュ列にならない。replay_verify は sim の中身しか見ないので、静的に見える include で守る。
#   13-a: Core / Engine / GameLogic / Shared が Net/ Platform/Net/ Server/ GameLift を include しない
#         (許可リストは下。各行に「sim から到達するか」の判定理由を書く)
#   13-b: Session/ (sim 側の型の置き場) は Net/ Platform/Net/ を include しない (Net → Session は可、逆は不可)
#   13-c: GameLift SDK のヘッダ / lib 名は build\Server.vcxproj と src\Server\ 以外に現れない
#   13-d (M93): EOS SDK の名前は src\Engine\Engine\Online\Eos\ と build\Common.props 以外に現れない。
#         Online\ (ロビー・P2P・ボイス) も 13-a の監視対象に含める (実時間と SDK コールバックの層)
$netIncludeRx = '^\s*#\s*include\s*[<"](?:[^>"]*(?:Engine[\\/]Net[\\/]|Engine[\\/]Online[\\/]|Platform[\\/]Net[\\/])|Server[\\/]|aws[\\/]gamelift|[^>"]*GameLiftServerAPI|eos_[a-z_]*\.h)'
$netGuardDirs = @('src\Engine\Core', 'src\Engine\Engine', 'src\GameLogic', 'src\Shared')
$netAllow = @(
    # Net/ 自身 (確定入力へ変換して sim に渡す側)
    @{ Path = 'src\Engine\Engine\Net\'; Reason = 'the net layer itself' },
    # Online/ (M93): ロビー・P2P・ボイス。ゲームの通信は Server.exe と ClientSession の既存プロトコルを運ぶだけで sim に触れない
    @{ Path = 'src\Engine\Engine\Online\'; Reason = 'online services layer (lobby / p2p relay / voice), outside the sim' },
    # tick ループ: ネットの組み立てを担う唯一の場所。sim へは確定入力 (ctx.inputs / systemInput) としてだけ入る
    @{ Path = 'src\Engine\Engine\Loop\EngineLoop.cpp'; Reason = 'loop owner: net values reach the sim only as confirmed inputs' },
    # CLI の解釈。NetRole 等は EngineConfig の POD として渡り、sim 状態には触れない
    @{ Path = 'src\Engine\Engine\App\'; Reason = 'startup / CLI parsing, not reachable from RunOneTick' },
    # NetRuntimeInfo (表示専用 POD) の実体を持ち、セッション構成では D14 の固定値で埋める (NetRuntime.h)。
    # NetSession.h は kNetProtoVersion と NetRole の値だけに使う。許可はこの 2 つの include だけ (OnlyInclude)
    @{ Path = 'src\Engine\Engine\Loop\HeadlessSim.cpp'; OnlyInclude = @('Engine/Engine/Net/NetRuntime.h', 'Engine/Engine/Net/NetSession.h'); Reason = 'owns the NetRuntimeInfo for the ABI Net* slots; reads kNetProtoVersion / NetRole values only' },
    # ★sim から到達する (スクリプトが tick 中に呼べる): ABI v13 の Net* スロットが NetRuntimeInfo
    # (表示専用・機種依存の POD) を読む。既存の経路で M81 は広げない (新スロットは確定入力から導く値だけ)。
    # 書き戻し禁止は NetRuntime.h の契約と desync 検出が防波堤
    # 許可は NetRuntime.h の include だけ (OnlyInclude)。Net/ の他のヘッダ (セッション本体) は引き込ませない
    @{ Path = 'src\Engine\Engine\Script\EngineApiTable.cpp'; OnlyInclude = 'Engine/Engine/Net/NetRuntime.h'; Reason = 'ABI v13 Net* slots read the display-only NetRuntimeInfo (existing path)' }
)
foreach ($d in $netGuardDirs) {
    $full = Join-Path $repo $d
    if (-not (Test-Path $full)) {
        Write-Host "ERROR [rule 13] missing directory: $d"
        $errors++
        continue
    }
    $files = Get-ChildItem -Recurse -File $full | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' }
    foreach ($f in $files) {
        $rel = [System.IO.Path]::GetRelativePath($repo, $f.FullName)
        $allowed = $false
        $onlyInclude = $null
        foreach ($a in $netAllow) {
            if ($rel.StartsWith($a.Path, [System.StringComparison]::OrdinalIgnoreCase)) {
                if ($a.ContainsKey('OnlyInclude')) { $onlyInclude = $a.OnlyInclude } else { $allowed = $true }
                break
            }
        }
        if ($allowed) { continue }
        $lineNo = 0
        foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
            $lineNo++
            if ($line -match $netIncludeRx) {
                # ファイル単位ではなく特定ヘッダの include だけを許す項目
                $permitted = $false
                foreach ($oi in $onlyInclude) { if ($line.Contains($oi)) { $permitted = $true } }
                if ($permitted) { continue }
                Write-Host "ERROR [rule 13-a] $($f.FullName):${lineNo}: sim-side code must not include net / hosting headers (add to the allow list only after checking it is unreachable from RunOneTick)"
                $errors++
            }
        }
    }
}
$sessionDir = Join-Path $repo 'src\Engine\Engine\Session'
if (Test-Path $sessionDir) {
    foreach ($f in (Get-ChildItem -Recurse -File $sessionDir | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
        $lineNo = 0
        foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
            $lineNo++
            if ($line -match '^\s*#\s*include\s*[<"][^>"]*(Engine[\\/]Net[\\/]|Platform[\\/]Net[\\/])') {
                Write-Host "ERROR [rule 13-b] $($f.FullName):${lineNo}: Session/ is the sim-side type home and must not depend on Net/"
                $errors++
            }
        }
    }
}
$gameLiftRx = 'aws-cpp-sdk-gamelift|aws[\\/]gamelift|GameLiftServerAPI|gamelift-server-sdk'
foreach ($f in (Get-ChildItem -Recurse -File "$repo\src" | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    if ($f.FullName.StartsWith((Join-Path $repo 'src\Server') + '\', [System.StringComparison]::OrdinalIgnoreCase)) { continue }
    Test-CodeLines $f $gameLiftRx 'rule 13-c' 'GameLift SDK names are allowed only in src\Server and build\Server.vcxproj'
}
foreach ($f in (Get-ChildItem -Recurse -File "$repo\build" | Where-Object { $_.Extension -in '.vcxproj', '.props', '.targets', '.filters' })) {
    if ($f.Name -in 'Server.vcxproj', 'Server.vcxproj.filters') { continue }
    foreach ($h in (Select-String -Path $f.FullName -Pattern $gameLiftRx)) {
        Write-Host "ERROR [rule 13-c] $($h.Path):$($h.LineNumber): GameLift SDK names are allowed only in build\Server.vcxproj"
        $errors++
    }
}

# 13-d (M93): EOS SDK の名前は Online\Eos\ と build\Common.props だけ
$eosRx = 'eos_[a-z_]+\.h|EOSSDK-Win64|\bEOS_[A-Z][A-Za-z]+_[A-Za-z]'
$eosDir = (Join-Path $repo 'src\Engine\Engine\Online\Eos') + '\'
foreach ($f in (Get-ChildItem -Recurse -File "$repo\src" | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    if ($f.FullName.StartsWith($eosDir, [System.StringComparison]::OrdinalIgnoreCase)) { continue }
    Test-CodeLines $f $eosRx 'rule 13-d' 'EOS SDK names are allowed only in src\Engine\Engine\Online\Eos'
}
foreach ($f in (Get-ChildItem -Recurse -File "$repo\build" | Where-Object { $_.Extension -in '.vcxproj', '.props', '.targets', '.filters' })) {
    if ($f.Name -in 'Common.props', 'Engine.vcxproj', 'Engine.vcxproj.filters') { continue }
    foreach ($h in (Select-String -Path $f.FullName -Pattern 'EOSSDK|eos-sdk')) {
        Write-Host "ERROR [rule 13-d] $($h.Path):$($h.LineNumber): EOS SDK names are allowed only in build\Common.props"
        $errors++
    }
}

# 規則 14: 改行の統一 (M91 追補 sub-12、正本: .gitattributes)
# (a) index のテキストに CRLF / 混在が無いこと (blob は常に LF)
# (b) .gitattributes が eol=crlf とした種類 (.bat や VS のプロジェクト) が、作業ツリーで CRLF であること
# (c) LF 規則のテキストが作業ツリーで CR を含まないこと (エンジンやツールが CRLF で書いた追跡ファイルの検出)
$eolLines = @(& git -C $repo ls-files --eol)
if ($LASTEXITCODE -ne 0 -or $eolLines.Count -eq 0) {
    Write-Host "ERROR [rule 14] git ls-files --eol failed"
    $errors++
}
foreach ($l in $eolLines) {
    if ($l -notmatch '^i/(\S+)\s+w/(\S+)\s+attr/(.*?)\s*	(.+)$') { continue }
    $idx = $Matches[1]; $wt = $Matches[2]; $attr = $Matches[3]; $path = $Matches[4]
    if ($idx -eq 'crlf' -or $idx -eq 'mixed') {
        Write-Host "ERROR [rule 14-a] ${path}: index has $idx line endings (must be LF)"
        $errors++
    }
    if ($attr -match 'eol=crlf' -and $wt -ne 'crlf') {
        Write-Host "ERROR [rule 14-b] ${path}: .gitattributes says eol=crlf but the working tree is $wt (re-checkout: docs/line-endings.md)"
        $errors++
    }
    if ($attr -notmatch 'eol=crlf' -and $attr -ne '-text' -and ($wt -eq 'crlf' -or $wt -eq 'mixed')) {
        Write-Host "ERROR [rule 14-c] ${path}: the working tree is $wt but the file is an LF text (docs/line-endings.md)"
        Write-Host "    fix: git rm --cached -q -- `"$path`" ; git checkout -- `"$path`""
        Write-Host "    WARNING: that fix discards uncommitted edits of the file. git add or commit it first (the index stores LF, so the content is kept)."
        $errors++
    }
}

# 規則 15: エンジン MCP サーバ (M87)。設計の正本: plans\エンジンMCPサーバ.md
# 15-a  索引ダンプ (Editor\Tools\EngineIndexDump) を Engine / Runtime / GameLogic / Shared / Server から include しない
#       (--dump-index は Editor 層の機能。下位層から Editor を引く逆依存を作らない)
# 15-b  索引ダンプの実装が include してよいヘッダは許可リストだけ。World / EngineLoop / TickRunner など
#       sim を動かすヘッダを足すと、ダンプが sim の状態に触れうる (許可リスト方式なので足すたびにここで止まる)
# 15-c  (M87b) tools\mcp\src で子プロセスを起動してよいファイルは許可リストだけ
# 15-d  (M87b) tools\mcp\src でファイルを書く API を使ってよいファイルは許可リストだけ
# 15-e  (M87c) replay_verify.bat の :job_* 集合 == -Jobs 列 == tools\mcp\src\verify.rs のジョブ表
# 15-f  gen_engine_index.ps1 -CheckOnly が成功する (索引の静的パースが静かに 0 件へ壊れるのを CI で止める)
$mcpRoots = @('Engine', 'Runtime', 'GameLogic', 'Shared', 'Server')
$srcRootFull = (Resolve-Path -LiteralPath $srcDirs[0]).Path.TrimEnd([char]92)
foreach ($f in (Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    $rel = $f.FullName.Substring($srcRootFull.Length).TrimStart([char]92)
    $top = ($rel -split '[\\/]')[0]
    if ($mcpRoots -contains $top) {
        Test-CodeLines $f '#\s*include\s*"[^"]*EngineIndexDump' 'rule 15-a' 'EngineIndexDump is an Editor-layer feature - do not include it from Engine / Runtime / GameLogic / Shared / Server'
    }
}
$indexDumpAllowed = @(
    'Editor/Tools/EngineIndexDump.h', 'Engine/Core/Ecs/ComponentRegistry.h', 'Engine/Core/Ecs/Components.h',
    'Engine/Core/Ecs/Reflection.h', 'Engine/Platform/PathUtil.h', 'Engine/Engine/App/EngineCli.h',
    'Engine/Engine/Demo/ShowcaseScenes.h'
)
foreach ($name in 'EngineIndexDump.cpp', 'EngineIndexDump.h') {
    $path = Join-Path $srcDirs[0] "Editor\Tools\$name"
    if (-not (Test-Path -LiteralPath $path)) { continue }
    $lineNo = 0
    foreach ($line in [System.IO.File]::ReadLines($path)) {
        $lineNo++
        if ($line -match '^\s*#\s*include\s*"([^"]+)"' -and $indexDumpAllowed -notcontains $Matches[1]) {
            Write-Host "ERROR [rule 15-b] ${path}:${lineNo}: $($Matches[1]) is not in the allow list (the index dump must not pull in headers that run the sim)"
            $errors++
        }
    }
}
# 15-c / 15-d: MCP サーバが外へ手を伸ばす経路 (子プロセス起動・ファイル書き込み) を許可リストのファイルに閉じ込める。
# 許可リストは、その経路を足すサブがここを編集して広げる (M87c: verify.rs, M87d: notes.rs, M104h: track_client.rs)。
# verify.rs が書くのは cache\mcp_logs の create_dir_all だけ (ログ本体は子の cmd が > で書く)。notes.rs は追記モードの OpenOptions と create_dir_all だけ。
# track_client.rs は追跡サービスの pipe を開く OpenOptions だけ (サービスの起動はここで許可。MCP は .mye\ai_changes を書かない)。
# 許可ファイルの外で使うと、読み取り専用のはずの search / describe が副作用を持てるようになる。
$mcpSrcDir = if ($McpSourceDir -ne '') { $McpSourceDir } else { Join-Path $repo 'tools\mcp\src' }
$mcpSpawnAllowed = @('verify.rs', 'track_client.rs')
$mcpWriteAllowed = @{
    'verify.rs' = @('create_dir_all')
    'notes.rs'  = @('create_dir_all', 'OpenOptions')
    'track_client.rs' = @('OpenOptions')
}
$mcpFsWriteNames = @('write', 'create_dir', 'create_dir_all', 'rename', 'remove_file', 'remove_dir', 'remove_dir_all', 'copy', 'set_permissions', 'hard_link', 'symlink_file', 'symlink_dir')
$mcpSpawnPattern = '\bCommand\s*::\s*new\b|\bprocess\s*::\s*Command\b|\.spawn\s*\(|\braw_arg\s*\(|\bCommandExt\b'
# ファイルごとに許可された API だけを禁止パターンから外す (許可の単位は「ファイル x API」)
function Get-McpWritePattern([string[]]$allowedApis) {
    $names = ($mcpFsWriteNames | Where-Object { $allowedApis -notcontains $_ }) -join '|'
    $pattern = "\bfs\s*::\s*($names)\b|\buse\s+std::fs::($names)\b|\buse\s+std::fs::\{[^}]*\b($names)\b|\bFile\s*::\s*(create|create_new)\b"
    # File::options() は OpenOptions を返すだけの別名なので、同じ許可で扱う
    if ($allowedApis -notcontains 'OpenOptions') { $pattern += '|\bOpenOptions\b|\bFile\s*::\s*options\b' }
    return $pattern
}
if (Test-Path -LiteralPath $mcpSrcDir) {
    foreach ($f in (Get-ChildItem -Recurse -File -LiteralPath $mcpSrcDir -Filter '*.rs')) {
        if ($mcpSpawnAllowed -notcontains $f.Name) {
            Test-CodeLines $f $mcpSpawnPattern 'rule 15-c' 'starting a child process is only allowed in the files listed in $mcpSpawnAllowed (tools\check_rules.ps1)'
        }
        $allowedApis = if ($mcpWriteAllowed.ContainsKey($f.Name)) { [string[]]$mcpWriteAllowed[$f.Name] } else { [string[]]@() }
        Test-CodeLines $f (Get-McpWritePattern $allowedApis) 'rule 15-d' 'this file may not use that file-writing / creating / deleting API; the allowed (file, API) pairs are in $mcpWriteAllowed (tools\check_rules.ps1)'
    }
}
# 15-e: verify_job のジョブ表 (verify.rs の JOBS) を replay_verify.bat の :job_* ラベル集合 / -Jobs 列と照合する。
# ジョブを足して表だけ更新し忘れると、足したジョブが verify_job から静かに起動できないままになる。
$rvBat = if ($ReplayVerifyBat -ne '') { $ReplayVerifyBat } else { Join-Path $repo 'tools\replay_verify.bat' }
$verifyRs = Join-Path $mcpSrcDir 'verify.rs'
if ((Test-Path -LiteralPath $rvBat) -and (Test-Path -LiteralPath $verifyRs)) {
    $rvText = [System.IO.File]::ReadAllText($rvBat)
    $labelJobs = @([regex]::Matches($rvText, '(?m)^:job_([A-Za-z0-9_]+)\s*$') | ForEach-Object { $_.Groups[1].Value })
    $listJobs = @()
    if ($rvText -match '-Jobs\s+"([^"]+)"') { $listJobs = @($Matches[1] -split ',') }
    $rsText = [System.IO.File]::ReadAllText($verifyRs)
    $tableJobs = @()
    if ($rsText -match '(?s)pub const JOBS:[^=]*=\s*\[(.*?)\];') {
        $tableJobs = @([regex]::Matches($Matches[1], '"([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
    }
    if ($labelJobs.Count -eq 0 -or $listJobs.Count -eq 0 -or $tableJobs.Count -eq 0) {
        Write-Host "ERROR [rule 15-e] could not read the job names (labels=$($labelJobs.Count) -Jobs=$($listJobs.Count) verify.rs=$($tableJobs.Count))"
        $errors++
    } else {
        # 集合の差 (:job_ ラベル / -Jobs 列 / JOBS) と、-Jobs 列と JOBS の並び
        $sources = [ordered]@{ ':job_* labels' = $labelJobs; '-Jobs list' = $listJobs; 'verify.rs JOBS' = $tableJobs }
        foreach ($a in $sources.Keys) {
            foreach ($b in $sources.Keys) {
                if ($a -eq $b) { continue }
                foreach ($n in $sources[$a]) {
                    if ($sources[$b] -notcontains $n) {
                        Write-Host "ERROR [rule 15-e] job '$n' is in $a but not in ${b}: keep replay_verify.bat and tools\mcp\src\verify.rs in sync"
                        $errors++
                    }
                }
            }
        }
        if (($listJobs -join ',') -ne ($tableJobs -join ',') -and
            @($listJobs | Where-Object { $tableJobs -contains $_ }).Count -eq $listJobs.Count -and $listJobs.Count -eq $tableJobs.Count) {
            Write-Host "ERROR [rule 15-e] the order of -Jobs in replay_verify.bat differs from verify.rs JOBS"
            $errors++
        }
    }
}
& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'gen_engine_index.ps1') -CheckOnly | ForEach-Object { if ($_ -like 'ERROR*') { Write-Host $_ } }
if ($LASTEXITCODE -ne 0) {
    Write-Host "ERROR [rule 15-f] tools\gen_engine_index.ps1 -CheckOnly failed (the static parsers of the engine index are broken)"
    $errors++
}
# 規則 16: 生の D3D / DXGI 型の居場所 (M93b。engine_spec §6.3 / AGENTS 4.1 の「Renderer の外へ出さない」の実態)
# 仕様の境界は実装では Engine 層の描画系 (Rendering / Particles の両バックエンド / UI・Vfx の描画器 /
# RtScene / ProbeBaker / EngineLoop の描画先) と、Editor のサムネイル・プレビュー (ImGui のテクスチャ ID が
# SRV そのもの) まで広がっている。文章で境界を狭めても実装は戻らないので、**今ある場所を許可リストで
# 固定し、新しい場所へ広がるのを止める** (ラチェット)。許可リストへ足すのは設計判断 — 理由を書き、
# engine_spec §6.3 の表も同時に直すこと。
#   16-a: 下の guard ディレクトリのソースは、許可リスト以外で d3d11* / dxgi* / d3dcompiler の include と
#         ID3D11* / IDXGI* / D3D11_* / DXGI_* の識別子をコード行 (// コメントは除外) に持たない
#   16-b: 許可リストのファイルが無くなったら項目を消す (死んだ許可を残さない)
$d3dIncludeRx = '^\s*#\s*include\s*[<"](?:d3d11|dxgi|d3dcompiler|d3d11shader)[^>"]*[>"]'
$d3dIdentRx = '\bID3D11\w+|\bIDXGI\w+|\bD3D11_[A-Z0-9_]+\b|\bDXGI_[A-Z0-9_]+\b'
$d3dGuardDirs = @('src\Engine\Core', 'src\Engine\Engine', 'src\Editor', 'src\Runtime', 'src\GameLogic', 'src\Shared', 'src\Server', 'src\Launcher')
$d3dAllow = @(
    # ---- Engine 層の描画系 (Renderer のパスへ RTV / SRV / バッファを渡す側) ----
    @{ Path = 'src\Engine\Engine\Rendering\RenderSystem.h'; Reason = 'FrameTarget (RTV / DSV) と各パスへの受け渡し' },
    @{ Path = 'src\Engine\Engine\Rendering\RenderSystem.cpp'; Reason = 'FrameTarget (RTV / DSV) と各パスへの受け渡し' },
    @{ Path = 'src\Engine\Engine\Rendering\ProbeBaker.h'; Reason = '反射プローブ焼きの一時レンダーターゲット (M56e)' },
    @{ Path = 'src\Engine\Engine\Rendering\ProbeBaker.cpp'; Reason = '反射プローブ焼きの一時レンダーターゲット (M56e)' },
    @{ Path = 'src\Engine\Engine\Particles\CpuParticleBackend.h'; Reason = 'CPU 粒子のインスタンスバッファ (M5)' },
    @{ Path = 'src\Engine\Engine\Particles\CpuParticleBackend.cpp'; Reason = 'CPU 粒子のインスタンスバッファ (M5)' },
    @{ Path = 'src\Engine\Engine\Particles\GpuParticleBackend.h'; Reason = 'GPU 粒子 (Compute + indirect draw、M5)' },
    @{ Path = 'src\Engine\Engine\Particles\GpuParticleBackend.cpp'; Reason = 'GPU 粒子 (Compute + indirect draw、M5)' },
    @{ Path = 'src\Engine\Engine\UI\UIRenderer.h'; Reason = 'ゲーム内 UI の描画器 (M21)' },
    @{ Path = 'src\Engine\Engine\UI\UIRenderer.cpp'; Reason = 'ゲーム内 UI の描画器 (M21)' },
    @{ Path = 'src\Engine\Engine\Vfx\VfxRenderer.h'; Reason = 'Sprite / Trail / TextMesh の描画器 (M29)' },
    @{ Path = 'src\Engine\Engine\Vfx\VfxRenderer.cpp'; Reason = 'Sprite / Trail / TextMesh の描画器 (M29)' },
    @{ Path = 'src\Engine\Engine\RayTracing\RtScene.h'; Reason = 'BVH の GPU バッファ (M46)' },
    @{ Path = 'src\Engine\Engine\RayTracing\RtScene.cpp'; Reason = 'BVH の GPU バッファ (M46)' },
    @{ Path = 'src\Engine\Engine\Loop\EngineLoop.cpp'; Reason = 'ImGui だけのフレームの描画先クリア' },
    # ---- GPU を直接叩く selftest (製品コードの境界ではない) ----
    @{ Path = 'src\Engine\Engine\Asset\MeshLodSelfTest.cpp'; Reason = 'selftest: LOD の index buffer を直接作る' },
    @{ Path = 'src\Engine\Engine\Compute\ComputeServiceSelfTest.cpp'; Reason = 'selftest: Fx バッファの GPU 側を直接読む' },
    @{ Path = 'src\Engine\Engine\Compute\KernelSelfTest.cpp'; Reason = 'selftest: カーネルを GPU で直接走らせる' },
    @{ Path = 'src\Engine\Engine\Loop\DeviceRecoverySelfTest.cpp'; Reason = 'selftest: デバイス消失の疑似発生 (M88)' },
    @{ Path = 'src\Engine\Engine\Vfx\VfxSelfTest.cpp'; Reason = 'selftest: 描画器の GPU 側を直接検査する' },
    # ---- Editor 層: ImGui のテクスチャ ID は SRV そのもの (imgui_impl_dx11 の契約) ----
    @{ Path = 'src\Editor\Asset\AssetPreviewCache.h'; Reason = 'サムネイル / マテリアルプレビューの RT と SRV' },
    @{ Path = 'src\Editor\Asset\AssetPreviewCache.cpp'; Reason = 'サムネイル / マテリアルプレビューの RT と SRV' },
    @{ Path = 'src\Editor\Project\ProjectManager.cpp'; Reason = 'プロジェクト管理画面のバックバッファクリア' },
    @{ Path = 'src\Editor\Windows\Animation\AnimationPreviewWindow.cpp'; Reason = 'プレビュー RT の形式指定 (M89n)' },
    @{ Path = 'src\Editor\Windows\Project\ScenePreviewWindow.cpp'; Reason = 'Before / After 比較の RT の形式指定 (M104s。AnimationPreviewWindow と同じ。ChangeTracking の下には足さない)' },
    @{ Path = 'src\Editor\Windows\Asset\AssetBrowserWindow.cpp'; Reason = 'サムネイル SRV を ImGui::Image へ渡す' },
    @{ Path = 'src\Editor\Windows\Scene\InspectorWindowAssets.cpp'; Reason = 'マテリアルプレビュー SRV を ImGui::Image へ渡す (M93g までは InspectorWindow.cpp)' }
)
foreach ($a in $d3dAllow) {
    if (-not (Test-Path (Join-Path $repo $a.Path))) {
        Write-Host "ERROR [rule 16-b] allow list entry no longer exists: $($a.Path) (remove it)"
        $errors++
    }
}
foreach ($d in $d3dGuardDirs) {
    $full = Join-Path $repo $d
    if (-not (Test-Path $full)) {
        Write-Host "ERROR [rule 16] missing directory: $d"
        $errors++
        continue
    }
    $files = Get-ChildItem -Recurse -File $full | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' }
    foreach ($f in $files) {
        $rel = [System.IO.Path]::GetRelativePath($repo, $f.FullName)
        $allowed = $false
        foreach ($a in $d3dAllow) {
            if ($rel.Equals($a.Path, [System.StringComparison]::OrdinalIgnoreCase)) { $allowed = $true; break }
        }
        if ($allowed) { continue }
        $lineNo = 0
        foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
            $lineNo++
            $code = ($line -split '//', 2)[0]
            if ($code -match $d3dIncludeRx -or $code -match $d3dIdentRx) {
                Write-Host "ERROR [rule 16-a] $($f.FullName):${lineNo}: raw D3D / DXGI types stay inside the rendering boundary (src\Engine\Renderer + the rule 16 allow list). Wrap the handle or add the file to the list with a reason and update engine_spec §6.3"
                $errors++
                break # 1 ファイル 1 行で十分 (同じファイルで何十行も出さない)
            }
        }
    }
}

# 規則 17 (参考警告): 文書に残った開発機の絶対パス (M93d)
# AGENTS 第 1 章の「ユーザーへの報告では絶対パスを示す」はチャット向けの規則で、リポジトリの文書へ
# 書くと他の環境でリンクが切れる (2026-10-27 の照合で docs に 100 箇所以上残っていた)。
# 検査するのは開発機の実在するルートだけ (C:\HAL\、C:\HAKtokyo\、C:\Users\、file:///C:/)。
# README の `C:\MyGames\FirstGame` のような架空の例は対象にしない。
# 過去の事故や作業の記録として残す文書は下の許可リストに理由付きで載せる。警告扱い (exit code は変えない)
$docPathRx = '[A-Za-z]:[\\/](?:HAL|HAKtokyo|Users)[\\/]|file:///[A-Za-z]:/'
$docPathAllow = @(
    @{ Path = 'docs\dogfooding.md'; Reason = 'HAL Collector を作業したときのプロジェクト置き場 (記録)' },
    @{ Path = 'docs\adr\ADR-019-guid-subasset-keys.md'; Reason = '2 台の clone 先が違ったことが ADR の出所そのもの (記録)' }
)
$docRoots = @('docs', 'README.md', 'engine_spec.md', 'AGENTS.md')
foreach ($r in $docRoots) {
    $full = Join-Path $repo $r
    if (-not (Test-Path $full)) { continue }
    $docs = if ((Get-Item $full).PSIsContainer) { Get-ChildItem -Recurse -File $full | Where-Object { $_.Extension -eq '.md' } } else { @(Get-Item $full) }
    foreach ($f in $docs) {
        $rel = [System.IO.Path]::GetRelativePath($repo, $f.FullName)
        $skip = $false
        foreach ($a in $docPathAllow) {
            if ($rel.Equals($a.Path, [System.StringComparison]::OrdinalIgnoreCase)) { $skip = $true; break }
        }
        if ($skip) { continue }
        $lineNo = 0
        foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
            $lineNo++
            if ($line -match $docPathRx) {
                Write-Host "WARN  [rule 17] $($f.FullName):${lineNo}: machine-specific absolute path in a document (use a repository-relative link)"
                $warnings++
            }
        }
    }
}

# 規則 18: かき乱しフィールド (M96) の sim は CRT の超越関数を使わない
# sim の結果は Debug / Release / WARP でビット一致が要る (AGENTS 4.3、engine_spec §11.3)。CRT の exp / pow / log / sin / cos 等は
# 実装ごとに最後の 1 ビットが違いうるので、src\Engine\Engine\Disturbance\ の計算は + - * / sqrt floor min max だけで書く。
# 指数的な減衰は「残し率 (keep / tick)」の乗算で表す。許可リストは描画への詰め替えのファイル (sim の値を読んで GPU 用に並べ替えるだけ)
# と selftest (期待値の計算に何を使ってもよい)。-SourceRoot でフィクスチャを差し替えて自己検査できる
$simMathRx = '\b(?:std::)?(?:exp|expf|exp2|expm1|pow|powf|log|logf|log2|log10|log1p|sin|sinf|cos|cosf|tan|tanf|atan|atanf|atan2|atan2f|asin|asinf|acos|acosf|sinh|cosh|tanh|cbrt|hypot)\s*\(|\bXM\w*(?:Sin|Cos|Tan|Exp|Log|Pow)\w*\s*\('
$simMathAllow = @(
    @{ Suffix = 'SelfTest.cpp'; Reason = 'selftest: 期待値の計算は sim ではない' },
    @{ Suffix = 'SelfTest.h'; Reason = 'selftest' }
)
foreach ($f in Get-Sources) {
    if ($f.FullName -notmatch '[\\/]Engine[\\/]Engine[\\/]Disturbance[\\/]') { continue }
    $skip = $false
    foreach ($a in $simMathAllow) {
        if ($f.Name.EndsWith($a.Suffix, [System.StringComparison]::OrdinalIgnoreCase)) { $skip = $true; break }
    }
    if ($skip) { continue }
    $lineNo = 0
    foreach ($line in [System.IO.File]::ReadLines($f.FullName)) {
        $lineNo++
        $code = ($line -split '//', 2)[0]
        if ($code -cmatch $simMathRx) {
            Write-Host "ERROR [rule 18] $($f.FullName):${lineNo}: transcendental math in the disturbance sim (use only + - * / sqrt floor min max; express decay as a keep rate)"
            $errors++
        }
    }
}

# 規則 19: AI Change Tracking (M104) は Editor 層に閉じ込める
# 追跡 (サービスへの接続・モデル) は **sim に 1 バイトも触らない**ことが存在条件。規則 12 (Source control) と同じ理由で、
# Engine / Runtime / GameLogic / Shared / Server から Editor\ChangeTracking\ を include した瞬間に「ワールドハッシュに関係しない」
# という主張が崩れ、replay_verify では**捕まらない** (割れるのは「AI が編集した直後に Editor を開いていたとき」だけで、再現条件が残らない)。
# 静的に見えるのは include だけなので、そこを機械検査する。-SourceRoot でフィクスチャを差し替えて自己検査できる (check_rules_selftest.ps1)
$trackingRoots = @('Engine', 'Runtime', 'GameLogic', 'Shared', 'Server')
foreach ($f in (Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    $rel = $f.FullName.Substring($srcRootFull.Length).TrimStart([char]92)
    $top = ($rel -split '[\\/]')[0]
    if ($trackingRoots -contains $top) {
        Test-CodeLines $f '#\s*include\s*[<"][^>"]*ChangeTracking[\\/]' 'rule 19' 'AI Change Tracking is an Editor-layer feature - do not include it from Engine / Runtime / GameLogic / Shared / Server'
    }
}

# 規則 20: 埋め込みブラウザ (M105) は Editor 層に閉じ込める
# 別プロセスのブラウザ窓をメイン窓の子にする機能 (入力キューが結合する) は、エディタの UI 状態であって sim の入力ではない。
# Engine / Runtime / GameLogic / Shared / Server から Editor\Tools\Browser\ を include した瞬間に、ゲーム側が他プロセスの窓と結合する。
# 静的に見えるのは include だけなので、そこを機械検査する (規則 19 と同じ作り。-SourceRoot でフィクスチャを差し替えて自己検査できる)
$browserRoots = @('Engine', 'Runtime', 'GameLogic', 'Shared', 'Server')
foreach ($f in (Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    $rel = $f.FullName.Substring($srcRootFull.Length).TrimStart([char]92)
    $top = ($rel -split '[\\/]')[0]
    if ($browserRoots -contains $top) {
        Test-CodeLines $f '#\s*include\s*[<"][^>"]*Editor[\\/]Tools[\\/]Browser[\\/]' 'rule 20' 'the embedded browser is an Editor-layer feature - do not include it from Engine / Runtime / GameLogic / Shared / Server'
    }
}

# 規則 21: 統合ターミナル (M106) は Editor 層に閉じ込める
# 子プロセス (シェル) と疑似コンソール (ConPTY) を持つ機能は、エディタの UI 状態であって sim の入力ではない。
# Engine / Runtime / GameLogic / Shared / Server から Editor\Tools\Terminal\ を include した瞬間に、ゲート側が他プロセスの入出力と結合する。
# 静的に見えるのは include だけなので、そこを機械検査する (規則 19 / 20 と同じ作り。-SourceRoot でフィクスチャを差し替えて自己検査できる)
$terminalRoots = @('Engine', 'Runtime', 'GameLogic', 'Shared', 'Server')
foreach ($f in (Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    $rel = $f.FullName.Substring($srcRootFull.Length).TrimStart([char]92)
    $top = ($rel -split '[\\/]')[0]
    if ($terminalRoots -contains $top) {
        Test-CodeLines $f '#\s*include\s*[<"][^>"]*Editor[\\/]Tools[\\/]Terminal[\\/]' 'rule 21' 'the integrated terminal is an Editor-layer feature - do not include it from Engine / Runtime / GameLogic / Shared / Server'
    }
}

# 規則 22: GameLift 窓 (M107) は Editor 層に閉じ込める
# aws CLI を子プロセスとして呼ぶ機能は、エディタの UI 状態であって sim の入力ではない。
# Engine / Runtime / GameLogic / Shared / Server から Editor\Tools\GameLift\ を include した瞬間に、ゲーム側が外部 CLI の結果と結合する。
# 静的に見えるのは include だけなので、そこを機械検査する (規則 19〜21 と同じ作り。-SourceRoot でフィクスチャを差し替えて自己検査できる)
$gameLiftRoots = @('Engine', 'Runtime', 'GameLogic', 'Shared', 'Server')
foreach ($f in (Get-ChildItem -Recurse -File $srcDirs | Where-Object { $_.Extension -in '.cpp', '.h', '.hpp', '.inl' })) {
    $rel = $f.FullName.Substring($srcRootFull.Length).TrimStart([char]92)
    $top = ($rel -split '[\\/]')[0]
    if ($gameLiftRoots -contains $top) {
        Test-CodeLines $f '#\s*include\s*[<"][^>"]*Editor[\\/]Tools[\\/]GameLift[\\/]' 'rule 22' 'the GameLift window is an Editor-layer feature - do not include it from Engine / Runtime / GameLogic / Shared / Server'
    }
}

Write-Host "=== result: $errors error(s), $warnings warning(s) ==="
if ($errors -gt 0) { exit 1 }
exit 0
