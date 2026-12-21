param([switch]$Pair)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location -LiteralPath "$PSScriptRoot/.."
try {
    $env:DEVKITPRO = (Resolve-Path -LiteralPath build/opt/devkitpro).Path.Replace('\','/')
    $env:DEVKITA64 = "$env:DEVKITPRO/devkitA64"
    $bin = "$env:DEVKITA64/bin/aarch64-none-elf"
    $tools = "$env:DEVKITPRO/tools/bin"
    $nx = "$env:DEVKITPRO/libnx"
    if ($Pair) {
        $id = '00FF5241494C5047'
        $name = 'pair-link'
        $source = 'bridge/pair_helper.c'
        $out = 'build/pair-helper'
        $dest = "pair-manual/atmosphere/contents/$id"
        $verificationArgs = @('--pair')
    } else {
        $id = '00FF5241494C4247'
        $name = 'rail-bridge'
        $source = 'bridge/helper.c'
        $out = 'build/helper'
        $dest = "manual/atmosphere/contents/$id"
        $verificationArgs = @()
    }
    New-Item -ItemType Directory -Force -Path "$out/exefs" | Out-Null

    $flags = @('-std=gnu17','-Os','-Wall','-Wextra','-Werror','-fPIE','-fno-common',
               '-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-D__SWITCH__',
               '-ffunction-sections','-fdata-sections',"-isystem$nx/include")
    & "$bin-gcc.exe" @flags $source "-specs=$nx/switch.specs" "-L$nx/lib" -lnx "-Wl,-Map,$out/module.map" -o "$out/module.elf"
    if ($LASTEXITCODE) { throw "$name helper compilation failed" }

    # Grant only linked SVCs from the expected startup, IPC and transfer-memory set.
    $allowed = @(2,3,5,6,7,11,21,22,26,27,31,33,38,40,41,81,82)
    $calls = [ordered]@{}
    $disassembly = & "$bin-objdump.exe" -d "$out/module.elf"
    if ($LASTEXITCODE) { throw 'Cannot inspect the linked helper' }
    foreach ($line in $disassembly) {
        if ($line -match '\bsvc\s+#0x([0-9a-f]+)') {
            $call = [Convert]::ToInt32($Matches[1],16)
            if ($call -notin $allowed) { throw "Unexpected syscall $call in helper" }
            $calls["svc$call"] = ('0x{0:x2}' -f $call)
        }
    }
    if (!$calls.Contains('svc21')) { throw 'Missing CreateTransferMemory syscall' }
    $npdm = [ordered]@{
        name = $name
        program_id = "0x$id"
        program_id_range_min = "0x$id"
        program_id_range_max = "0x$id"
        main_thread_stack_size = '0x8000'
        main_thread_priority = 44
        default_cpu_id = 3
        version = '0x0'
        system_resource_size = '0x0'
        optimize_memory_allocation = $false
        disable_device_address_space_merge = $false
        enable_alias_region_extra_size = $false
        prevent_code_reads = $false
        signature_key_generation = 0
        is_retail = $true
        pool_partition = 2
        is_64_bit = $true
        address_space_type = 1
        filesystem_access = @{permissions='0x0'}
        service_access = @('set:sys','hid:dbg')
        service_host = @()
        kernel_capabilities = @(
            @{type='kernel_flags'; value=@{highest_thread_priority=44;lowest_thread_priority=44;lowest_cpu_id=3;highest_cpu_id=3}},
            @{type='syscalls'; value=$calls},
            @{type='min_kernel_version'; value='0x0030'},
            @{type='handle_table_size'; value=64},
            @{type='debug_flags'; value=@{allow_debug=$false;force_debug_prod=$false;force_debug=$false}}
        )
    }
    $npdm | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath "$out/config.json" -Encoding ASCII
    & "$tools/npdmtool.exe" "$out/config.json" "$out/exefs/main.npdm"
    if ($LASTEXITCODE) { throw 'NPDM generation failed' }
    & "$tools/elf2nso.exe" "$out/module.elf" "$out/exefs/main"
    if ($LASTEXITCODE) { throw 'NSO generation failed' }
    & "$tools/build_pfs0.exe" "$out/exefs" "$out/exefs.nsp"
    if ($LASTEXITCODE) { throw 'ExeFS packaging failed' }
    & "$bin-size.exe" "$out/module.elf"

    # No flags directory. Only a manual launch should start the helper.
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    if (Get-ChildItem -LiteralPath $dest -Force | Where-Object Name -ne 'exefs.nsp') {
        throw 'Manual package directory contains unexpected files'
    }
    Copy-Item -LiteralPath "$out/exefs.nsp" -Destination "$dest/exefs.nsp" -Force
    python tests/verify_helper.py @verificationArgs
    if ($LASTEXITCODE) { throw "$name helper verification failed" }
} finally { Pop-Location }
