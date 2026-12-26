<#
.SYNOPSIS
  QuadMorphFilter auto version-up / build / Common Files copy script (MITOSIS-style pipeline)
.DESCRIPTION
  - Reads VERSION, by default bumps patch version +1 (1.1.0 -> 1.1.1 -> ...)
  - Configures with Ninja + C:/JUCE (JUCE 9.0.4)
  - Builds VST3, Standalone, and optional QuadMorphFilterTests
  - Rolls back VERSION automatically on build failure
  - Stages outputs to dist/latest and optionally mirrors VST3 to C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3
#>
param(
    [switch]$NoBump,
    [string]$SetVersion = "",
    [switch]$SkipCopy,
    [switch]$BuildTests,
    [string]$BuildDir = "out\build\x64-Release",
    [string]$Vst3DestDir = "C:\Program Files\Common Files\VST3"
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$VersionFile = Join-Path $RootDir "VERSION"
$FullBuildDir = Join-Path $RootDir $BuildDir

if (-not (Test-Path $VersionFile)) {
    throw "VERSION file not found: $VersionFile"
}

$OldVersion = (Get-Content -Raw $VersionFile).Trim()
if ($OldVersion -notmatch '^(\d+)\.(\d+)\.(\d+)$') {
    throw "Invalid VERSION format '$OldVersion'. Expected MAJOR.MINOR.PATCH (e.g. 1.1.0)"
}

$Major = [int]$Matches[1]
$Minor = [int]$Matches[2]
$Patch = [int]$Matches[3]

if ($SetVersion -ne "") {
    if ($SetVersion -notmatch '^(\d+)\.(\d+)\.(\d+)$') {
        throw "Invalid -SetVersion '$SetVersion'. Expected MAJOR.MINOR.PATCH"
    }
    $NewVersion = $SetVersion
}
elseif ($NoBump) {
    $NewVersion = $OldVersion
}
else {
    $Patch++
    $NewVersion = "$Major.$Minor.$Patch"
}

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host " QuadMorphFilter Build Pipeline  |  V$OldVersion -> V$NewVersion" -ForegroundColor Cyan
Write-Host "============================================================" -ForegroundColor Cyan

$VersionChanged = ($NewVersion -ne $OldVersion)
if ($VersionChanged) {
    [System.IO.File]::WriteAllText($VersionFile, "$NewVersion`n", (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "[1/4] Updated VERSION to $NewVersion" -ForegroundColor Green
} else {
    Write-Host "[1/4] Keeping VERSION at $NewVersion" -ForegroundColor Green
}

$BuildSucceeded = $false
try {
    $VsInstallPath = $null
    $VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $VsWhere) {
        $VsInstallPath = & $VsWhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
    }
    if (-not $VsInstallPath) {
        $Candidates = @(
            "C:\Program Files\Microsoft Visual Studio\18\Community",
            "C:\Program Files\Microsoft Visual Studio\18\Professional",
            "C:\Program Files\Microsoft Visual Studio\18\Enterprise",
            "C:\Program Files\Microsoft Visual Studio\2022\Community",
            "C:\Program Files\Microsoft Visual Studio\2022\Professional",
            "C:\Program Files\Microsoft Visual Studio\2022\Enterprise"
        )
        foreach ($c in $Candidates) {
            if (Test-Path $c) { $VsInstallPath = $c; break }
        }
    }

    if (-not $VsInstallPath) {
        throw "Visual Studio C++ toolchain not found."
    }

    $VsDevCmd = Join-Path $VsInstallPath "Common7\Tools\VsDevCmd.bat"
    $NinjaExe = Join-Path $VsInstallPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
    $CmakeExe = (Get-Command cmake -ErrorAction SilentlyContinue).Source
    if (-not $CmakeExe) {
        $CmakeExe = Join-Path $VsInstallPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    }

    $Targets = "QuadMorphFilter_VST3 QuadMorphFilter_Standalone"
    if ($BuildTests) {
        $Targets += " QuadMorphFilterTests"
    }

    Write-Host "[2/4] Configuring & Building VST3 + Standalone (V$NewVersion)..." -ForegroundColor Green

    # Regenerate Windows version resource (.rc/.res) whenever VERSION changes
    $RcFile = Join-Path $FullBuildDir "QuadMorphFilter_artefacts\JuceLibraryCode\QuadMorphFilter_resources.rc"
    if (Test-Path $RcFile) {
        $RcText = Get-Content -Path $RcFile -Raw -ErrorAction SilentlyContinue
        if ($RcText -notmatch [regex]::Escape("`"$NewVersion\0`"")) {
            Remove-Item -Path $RcFile -Force -ErrorAction SilentlyContinue
            Get-ChildItem -Path (Join-Path $FullBuildDir "CMakeFiles\QuadMorphFilter_rc_lib.dir") -Recurse -Filter *.res -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
        }
    }

    # Avoid LNK1104 if an older Standalone executable is still running/locked
    $ArtefactsBase = Join-Path $FullBuildDir "QuadMorphFilter_artefacts"
    foreach ($sub in @("Release", "RelWithDebInfo")) {
        $oldExe = Join-Path $ArtefactsBase "$sub\Standalone\Quad-Morph Filter.exe"
        if (Test-Path $oldExe) {
            try {
                [System.IO.File]::OpenWrite($oldExe).Close()
            }
            catch {
                $bak = "$oldExe.old"
                if (Test-Path $bak) { Remove-Item -Path $bak -Force -ErrorAction SilentlyContinue }
                Move-Item -Path $oldExe -Destination $bak -Force
            }
        }
    }

    $CopyFlag = if ($SkipCopy) { "OFF" } else { "ON" }
    $NeedConfigure = -not (Test-Path (Join-Path $FullBuildDir "build.ninja"))
    $CmdSteps = @()
    $CmdSteps += "set VSLANG=1033"
    $CmdSteps += "call `"$VsDevCmd`" -arch=x64 -host_arch=x64 >nul"
    $CmdSteps += "set _CL_=/Z7"
    if ($NeedConfigure) {
        $CmdSteps += "`"$CmakeExe`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$NinjaExe`" -DCMAKE_BUILD_TYPE=Release -DQUADMORPH_COPY_PLUGIN_AFTER_BUILD=$CopyFlag -S `"$RootDir`" -B `"$FullBuildDir`""
    } else {
        $CmdSteps += "`"$CmakeExe`" -DQUADMORPH_COPY_PLUGIN_AFTER_BUILD=$CopyFlag `"$FullBuildDir`""
    }
    $CmdSteps += "`"$CmakeExe`" --build `"$FullBuildDir`" --target $Targets"

    $CombinedCmd = $CmdSteps -join " && "
    & cmd.exe /c $CombinedCmd
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed with exit code $LASTEXITCODE"
    }

    $BuildSucceeded = $true

    $ConfigSubDir = if (Test-Path (Join-Path $ArtefactsBase "Release\VST3\Quad-Morph Filter.vst3")) { "Release" } else { "RelWithDebInfo" }
    $BuiltVst3 = Join-Path $ArtefactsBase "$ConfigSubDir\VST3\Quad-Morph Filter.vst3"
    $BuiltStandalone = Join-Path $ArtefactsBase "$ConfigSubDir\Standalone\Quad-Morph Filter.exe"

    if (-not (Test-Path $BuiltVst3)) { throw "Built VST3 not found: $BuiltVst3" }
    if (-not (Test-Path $BuiltStandalone)) { throw "Built Standalone not found: $BuiltStandalone" }

    $DistDir = Join-Path $RootDir "dist\latest"
    New-Item -ItemType Directory -Force -Path $DistDir | Out-Null
    Copy-Item -Path $BuiltStandalone -Destination (Join-Path $DistDir "Quad-Morph Filter.exe") -Force
    $DistVst3 = Join-Path $DistDir "Quad-Morph Filter.vst3"
    & robocopy $BuiltVst3 $DistVst3 /MIR /XF *.ilk *.pdb /NFL /NDL /NJH /NJS /NC /NS | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Failed to stage VST3 bundle to $DistVst3 (robocopy exit $LASTEXITCODE)" }

    Write-Host "[3/4] Outputs staged to $DistDir" -ForegroundColor Green
    Write-Host "      - Standalone : $DistDir\Quad-Morph Filter.exe"
    Write-Host "      - VST3       : $DistVst3"

    if (-not $SkipCopy) {
        $TargetVst3 = Join-Path $Vst3DestDir "Quad-Morph Filter.vst3"
        Write-Host "[4/4] Copying VST3 to $TargetVst3 ..." -ForegroundColor Green
        & robocopy $DistVst3 $TargetVst3 /MIR /R:1 /W:1 /NFL /NDL /NJH /NJS /NC /NS | Out-Null
        if ($LASTEXITCODE -lt 8) {
            Write-Host "      Copied successfully to $TargetVst3" -ForegroundColor Green
        }
        else {
            Write-Warning "Failed to copy VST3 to '$TargetVst3' (robocopy exit $LASTEXITCODE)."
            Write-Warning "Run in administrator PowerShell:"
            Write-Host "  robocopy `"$DistVst3`" `"$TargetVst3`" /MIR" -ForegroundColor Yellow
        }
    }
    else {
        Write-Host "[4/4] Skipped Common Files copy (-SkipCopy)" -ForegroundColor Yellow
    }

    Write-Host "============================================================" -ForegroundColor Cyan
    Write-Host " BUILD COMPLETE  |  QuadMorphFilter V$NewVersion" -ForegroundColor Cyan
    Write-Host "============================================================" -ForegroundColor Cyan
}
finally {
    if (-not $BuildSucceeded -and $VersionChanged) {
        [System.IO.File]::WriteAllText($VersionFile, "$OldVersion`n", (New-Object System.Text.UTF8Encoding($false)))
        Write-Warning "Build failed -> Rolled back VERSION to $OldVersion"
    }
}
