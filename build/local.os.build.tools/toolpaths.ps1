# ============================================================================
# toolpaths.ps1 - dove stanno gli strumenti (unica fonte di verita')
# ============================================================================
# Viene letto (dot-source) da brickos.ps1 e da build.ps1. Cerca in ordine:
#   1. i percorsi portatili sotto %TEMP%\opencode (quelli creati da Setup);
#   2. gli strumenti gia' nel PATH;
#   3. una ricerca mirata nelle cartelle di installazione note.
# Se non trova niente restituisce il percorso "previsto", cosi' Setup puo'
# dire esattamente cosa manca e dove lo mettera'.
# ============================================================================

$BrickOSTmp = Join-Path $env:TEMP 'opencode'

function Find-BrickOSTool {
    param([string[]]$Roots, [string]$Exe)
    foreach ($root in $Roots) {
        if (-not $root -or -not (Test-Path $root)) { continue }
        $hit = Get-ChildItem -Path $root -Filter $Exe -Recurse -File -ErrorAction SilentlyContinue |
               Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

function Resolve-BrickOSTool {
    param(
        [string[]]$Candidates,
        [string]$Command,
        [string[]]$SearchRoots
    )
    foreach ($c in $Candidates) {
        if ($c -and (Test-Path $c)) { return $c }
    }
    if ($Command) {
        $found = Get-Command $Command -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found -and $found.Source -and (Test-Path $found.Source)) { return $found.Source }
    }
    $hit = Find-BrickOSTool -Roots $SearchRoots -Exe ($Command + '.exe')
    if ($hit) { return $hit }
    return $null
}

$nasm = Resolve-BrickOSTool `
    -Candidates @((Join-Path $BrickOSTmp 'nasm\nasm-3.02\nasm.exe')) `
    -Command 'nasm' `
    -SearchRoots @((Join-Path $BrickOSTmp 'nasm'))
if (-not $nasm) { $nasm = Join-Path $BrickOSTmp 'nasm\nasm-3.02\nasm.exe' }

$gcc = Resolve-BrickOSTool `
    -Candidates @((Join-Path $BrickOSTmp 'i686-elf-tools\bin\i686-elf-gcc.exe')) `
    -Command 'i686-elf-gcc' `
    -SearchRoots @((Join-Path $BrickOSTmp 'i686-elf-tools'))
if (-not $gcc) { $gcc = Join-Path $BrickOSTmp 'i686-elf-tools\bin\i686-elf-gcc.exe' }

$gccDir = Split-Path -Parent $gcc
$ld = Resolve-BrickOSTool `
    -Candidates @((Join-Path $gccDir 'i686-elf-ld.exe')) `
    -Command 'i686-elf-ld' `
    -SearchRoots @((Join-Path $BrickOSTmp 'i686-elf-tools'))
if (-not $ld) { $ld = Join-Path $gccDir 'i686-elf-ld.exe' }

$oc = Resolve-BrickOSTool `
    -Candidates @((Join-Path $gccDir 'i686-elf-objcopy.exe')) `
    -Command 'i686-elf-objcopy' `
    -SearchRoots @((Join-Path $BrickOSTmp 'i686-elf-tools'))
if (-not $oc) { $oc = Join-Path $gccDir 'i686-elf-objcopy.exe' }

$qemu = Resolve-BrickOSTool `
    -Candidates @(
        (Join-Path $BrickOSTmp 'qemu\qemu-portable\qemu-system-x86_64.exe'),
        'C:\Program Files\qemu\qemu-system-x86_64.exe'
    ) `
    -Command 'qemu-system-x86_64' `
    -SearchRoots @(
        (Join-Path $BrickOSTmp 'qemu'),
        'C:\Program Files\qemu'
    )
if (-not $qemu) { $qemu = Join-Path $BrickOSTmp 'qemu\qemu-portable\qemu-system-x86_64.exe' }

$py = Resolve-BrickOSTool `
    -Candidates @() `
    -Command 'python' `
    -SearchRoots @(
        (Join-Path $env:LOCALAPPDATA 'Programs\Python'),
        'C:\Python312',
        'C:\Python311'
    )
if (-not $py) { $py = 'python' }
