<#
.SYNOPSIS
    将 WusicPlayer 的 MSVC 构建产物打包为可直接运行的目录。

.DESCRIPTION
    根据指定的构建配置（Release / Debug），复制 WusicPlayer.exe，调用 windeployqt
    部署 Qt 运行库与插件，复制外部 FFmpeg 运行时 DLL 以及项目翻译，输出到独立目录；
    可使用 -Zip 同时生成压缩包。

    默认从项目根目录的 build\msvc-<config> 读取构建产物，并优先从该构建目录的
    CMakeCache.txt 读取配置阶段使用的 CMAKE_PREFIX_PATH（Qt）与 FFMPEG_ROOT（FFmpeg）。

    注意：输出目录会被清空后重建，不会保留手工放入的额外文件。

.PARAMETER Config
    构建配置，可选 Release 或 Debug，默认 Release。
    Release 对应 build\msvc-release，Debug 对应 build\msvc-debug（可通过 -BuildDir 覆盖）。

.PARAMETER QtRoot
    MSVC 版 Qt 安装根目录（目录下需有 bin\windeployqt.exe）。
    省略时从构建目录的 CMakeCache.txt 中读取 CMAKE_PREFIX_PATH 的第一个路径项。

.PARAMETER FFmpegRoot
    FFmpeg 根目录（目录下需有 bin\ 子目录且包含运行时 DLL）。
    省略时从构建目录的 CMakeCache.txt 中读取 FFMPEG_ROOT。

.PARAMETER BuildDir
    构建输出目录（包含 WusicPlayer.exe 与 CMakeCache.txt）。
    默认：<项目根目录>\build\msvc-<config>；支持绝对路径或相对当前工作目录的路径。

.PARAMETER OutDir
    打包输出目录。默认：<项目根目录>\build\bundle-msvc-<config>；
    支持绝对路径或相对当前工作目录的路径。目录存在时会被删除并重建。

.PARAMETER Zip
    切换参数：打包完成后同时在 <项目根目录>\build\ 下生成
    WusicPlayer-msvc-<config>.zip。

.PARAMETER Help
    显示本帮助信息并退出；也可使用 -h。

.EXAMPLE
    pwsh -NoProfile -File .\script\bundle-msvc.ps1

    使用默认 Release 配置打包到 build\bundle-msvc-release。

.EXAMPLE
    pwsh -NoProfile -File .\script\bundle-msvc.ps1 -Config Debug -Zip

    打包 Debug 版，并生成 build\WusicPlayer-msvc-debug.zip。

.EXAMPLE
    pwsh -NoProfile -File .\script\bundle-msvc.ps1 -Config Release `
        -QtRoot C:\Qt\6.12.1\msvc2022_64 -FFmpegRoot C:\deps\ffmpeg `
        -BuildDir build\msvc-release -OutDir build\custom-bundle

    显式指定 Qt、FFmpeg、构建目录和输出目录。

.NOTES
    需要 PowerShell 7+（pwsh）或 Windows PowerShell。脚本可在任意目录调用，
    相对路径参数按当前工作目录解析。
    部署参数：windeployqt --no-translations --no-ffmpeg --compiler-runtime。
#>

param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",

    [string]$QtRoot,

    [string]$FFmpegRoot,

    [string]$BuildDir,

    [string]$OutDir,

    [switch]$Zip,

    [Alias("h")]
    [switch]$Help
)

$ErrorActionPreference = "Stop"

if ($Help) {
    Get-Help $PSCommandPath -Full | Out-String -Width 120 | Write-Host
    exit 0
}

$ScriptDir = $PSScriptRoot
if (-not $ScriptDir) {
    $ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$Root = (Resolve-Path (Join-Path $ScriptDir "..")).Path
$WorkingDir = (Get-Location).Path

function Resolve-FullPath {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [string]$BasePath = $WorkingDir
    )
    if ([System.IO.Path]::IsPathRooted($Path)) {
        return [System.IO.Path]::GetFullPath($Path)
    }
    return [System.IO.Path]::GetFullPath((Join-Path $BasePath $Path))
}

if (-not $BuildDir) {
    $BuildDir = Join-Path $Root "build\msvc-$($Config.ToLower())"
} else {
    $BuildDir = Resolve-FullPath -Path $BuildDir
}
if (-not $OutDir) {
    $OutDir = Join-Path $Root "build\bundle-msvc-$($Config.ToLower())"
} else {
    $OutDir = Resolve-FullPath -Path $OutDir
}

$exe = Join-Path $BuildDir "WusicPlayer.exe"
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "未找到构建产物: $exe。请先编译 $Config 配置，或通过 -BuildDir 指定构建目录。"
}

# 优先从构建缓存读取配置阶段使用的 Qt / FFmpeg 路径
$cacheFile = Join-Path $BuildDir "CMakeCache.txt"
function Get-CacheValue([string]$name) {
    if (-not (Test-Path -LiteralPath $cacheFile -PathType Leaf)) {
        return $null
    }
    $line = Select-String -LiteralPath $cacheFile -Pattern "^$name(:[^=]+)?=(.*)$" |
        Select-Object -First 1
    if (-not $line) {
        return $null
    }
    return $line.Matches[0].Groups[2].Value.Trim()
}

if (-not $QtRoot) {
    $prefix = Get-CacheValue "CMAKE_PREFIX_PATH"
    if ($prefix) {
        $QtRoot = ($prefix -split ';')[0]
        if ($QtRoot) {
            $QtRoot = Resolve-FullPath -Path $QtRoot -BasePath $Root
        }
    }
} else {
    $QtRoot = Resolve-FullPath -Path $QtRoot
}
if (-not $FFmpegRoot) {
    $FFmpegRoot = Get-CacheValue "FFMPEG_ROOT"
    if ($FFmpegRoot) {
        $FFmpegRoot = Resolve-FullPath -Path $FFmpegRoot -BasePath $Root
    }
} else {
    $FFmpegRoot = Resolve-FullPath -Path $FFmpegRoot
}
if (-not $QtRoot -or -not (Test-Path -LiteralPath (Join-Path $QtRoot "bin\windeployqt.exe") -PathType Leaf)) {
    throw "未找到 Qt (windeployqt.exe)。请通过 -QtRoot 指定 MSVC Qt 根目录，或检查 CMakeCache.txt 中的 CMAKE_PREFIX_PATH。"
}
if (-not $FFmpegRoot -or -not (Test-Path -LiteralPath (Join-Path $FFmpegRoot "bin") -PathType Container)) {
    throw "未找到 FFmpeg (bin/)。请通过 -FFmpegRoot 指定包含 bin/ 的目录，或检查 CMakeCache.txt 中的 FFMPEG_ROOT。"
}

$windeployqt = Join-Path $QtRoot "bin\windeployqt.exe"
$ffmpegBin   = Join-Path $FFmpegRoot "bin"

if (Test-Path -LiteralPath $OutDir) {
    Remove-Item -LiteralPath $OutDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Copy-Item -LiteralPath $exe -Destination $OutDir

# 部署 Qt 运行库与插件：
#  - 不部署 Qt 自带翻译，使用项目自己的 translations/*.qm
#  - 不部署 Qt 的 FFmpeg，项目使用外部 FFmpeg
#  - 附带 MSVC 运行库，便于无 VC Redist 的机器直接运行
$deployArgs = @(
    $(if ($Config -eq "Debug") { "--debug" } else { "--release" }),
    "--no-translations",
    "--no-ffmpeg",
    "--compiler-runtime"
)
& $windeployqt @deployArgs (Join-Path $OutDir "WusicPlayer.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt 失败，退出码 $LASTEXITCODE"
}

# 部署 FFmpeg 运行时 DLL
Copy-Item -Path (Join-Path $ffmpegBin "*.dll") -Destination $OutDir

# 部署项目翻译
$qmDir = Join-Path $BuildDir "translations"
if (Test-Path -LiteralPath $qmDir -PathType Container) {
    $qmFiles = @(Get-ChildItem -LiteralPath $qmDir -Filter "*.qm" -File)
    if ($qmFiles.Count -gt 0) {
        $outTranslations = Join-Path $OutDir "translations"
        New-Item -ItemType Directory -Force -Path $outTranslations | Out-Null
        foreach ($qm in $qmFiles) {
            Copy-Item -LiteralPath $qm.FullName -Destination $outTranslations
        }
    }
}

if ($Zip) {
    $zipPath = Join-Path $Root "build\WusicPlayer-msvc-$($Config.ToLower()).zip"
    if (Test-Path -LiteralPath $zipPath) {
        Remove-Item -LiteralPath $zipPath -Force
    }
    $zipDir = Split-Path -Parent $zipPath
    if (-not (Test-Path -LiteralPath $zipDir)) {
        New-Item -ItemType Directory -Force -Path $zipDir | Out-Null
    }
    Compress-Archive -Path $OutDir -DestinationPath $zipPath
    Write-Host "已生成压缩包: $zipPath"
}

Write-Host "打包完成: $OutDir"

