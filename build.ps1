param([string]$Toolchain = "$PSScriptRoot/build/opt/devkitpro", [switch]$Bridge, [switch]$Launcher, [switch]$Pair)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location -LiteralPath $PSScriptRoot
try {
    $env:DEVKITPRO = (Resolve-Path -LiteralPath $Toolchain).Path.Replace('\','/')
    $env:DEVKITA64 = "$env:DEVKITPRO/devkitA64"
    $nx = "$env:DEVKITPRO/libnx"
    $bin = "$env:DEVKITA64/bin/aarch64-none-elf"
    $tools = "$env:DEVKITPRO/tools/bin"
    New-Item -ItemType Directory -Force -Path build,sd/switch | Out-Null
    $flags = @('-std=gnu17','-O2','-Wall','-Wextra','-Werror','-fPIE','-fno-common',
               '-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-D__SWITCH__',
               '-ffunction-sections','-fdata-sections',"-isystem$nx/include")
    $icon="$nx/default_icon.jpg"
    if ($Pair) {
        $name='PairLink'
        $title='Pair Link'
        $version='1.2.2'
        $icon='assets/pair-link.jpg'
        $flags += '-DPAIR_LINK_ICON'
        $sources=@('bridge/pair_launch.c')
    } elseif ($Launcher) {
        $name='HandheldLink'
        $title='Handheld Link'
        $version='1.0.0'
        $sources=@('bridge/launch.c')
    } elseif ($Bridge) {
        $name='RailBridge'
        $title='Rail Bridge'
        $version='1.0.0'
        $sources=@('bridge/main.c','bridge/log.c')
    } else {
        $name='RailTrace'
        $title='Rail Trace'
        $version='1.1.1'
        $sources=@('source/main.c','source/logic.c','source/trace.c')
    }
    & "$bin-gcc.exe" @flags @sources source/input.c source/ui.c "-specs=$nx/switch.specs" "-L$nx/lib" -lnx -lm "-Wl,-Map,build/$name.map" -o "build/$name.elf"
    if ($LASTEXITCODE) { throw "Compilation failed" }
    & "$tools/nacptool.exe" --create $title 'Local utility' $version "build/$name.nacp"
    if ($LASTEXITCODE) { throw "NACP creation failed" }
    & "$tools/elf2nro.exe" "build/$name.elf" "sd/switch/$name.nro" "--icon=$icon" "--nacp=build/$name.nacp"
    if ($LASTEXITCODE) { throw "NRO creation failed" }
    & "$bin-size.exe" "build/$name.elf"
    Get-FileHash -LiteralPath "sd/switch/$name.nro"
    if ($Pair) {
        python tests/verify_nro.py --pair
        if ($LASTEXITCODE) { throw "Pair Link asset verification failed" }
        New-Item -ItemType Directory -Path pair-manual/switch -Force | Out-Null
        Copy-Item -LiteralPath "sd/switch/$name.nro" -Destination "pair-manual/switch/$name.nro"
    } elseif ($Launcher) {
        New-Item -ItemType Directory -Path manual/switch -Force | Out-Null
        Copy-Item -LiteralPath "sd/switch/$name.nro" -Destination "manual/switch/$name.nro"
    }
} finally { Pop-Location }
