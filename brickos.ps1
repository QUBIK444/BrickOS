# ============================================================================
# brickos.ps1 - menu unico per BrickOS: Setup / Build / Run
# ============================================================================
# Questo e' il file da lanciare. Fa tutto lui:
#   Setup   controlla che gli strumenti ci siano
#   Build   compila il kernel e RICREA disk.img (raw)
#   Run     avvia QEMU direttamente su disk.img
#
# Build chiede sempre come gestire /files, cioe' i file che crei dentro
# l'OS: puo' tenerli (non perde nulla), ripristinare i predefiniti, oppure
# unire le due versioni. "Differenze" mostra cosa cambierebbe prima di
# scegliere.
#
# Uso interattivo:
#   powershell -ExecutionPolicy Bypass -File .\brickos.ps1
#
# Uso automatico (senza menu):
#   .\brickos.ps1 -Action setup
#   .\brickos.ps1 -Action build -Files keep
#   .\brickos.ps1 -Action run
#   .\brickos.ps1 -Action build-run -Files reset
#
# Note:
#   - niente qcow2: QEMU usa disk.img raw cosi' com'e'.
#   - ogni Build ricrea disk.img da zero: per questo /files va importato
#     prima, se lo vuoi conservare.
#   - se il compilatore manca ma i binari gia' compilati ci sono, Build
#     rifa solo disk.img senza ricompilare (utile per cambiare /files).
# ============================================================================
[CmdletBinding()]
param(
    [ValidateSet('menu', 'setup', 'build', 'run', 'build-run')]
    [string]$Action = 'menu',

    [ValidateSet('keep', 'reset', 'merge')]
    [string]$Files = 'keep',

    [switch]$NoPause
)

$ErrorActionPreference = 'Stop'

$root    = $PSScriptRoot
$content = Join-Path $root 'build\buildfiles'
$tools   = Join-Path $root 'build\os.build.tools'
$disk    = Join-Path $root 'disk.img'
$tmp     = Join-Path $env:TEMP 'opencode'

$nasm = Join-Path $tmp 'nasm\nasm-3.02\nasm.exe'
$gcc  = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-gcc.exe'
$ld   = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-ld.exe'
$oc   = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-objcopy.exe'
$qemu = Join-Path $tmp 'qemu\qemu-portable\qemu-system-x86_64.exe'
$py   = 'python'

# ---------------------------------------------------------------- utilita' ---
function Write-Title($text) {
    Write-Host ''
    Write-Host ('=' * 64) -ForegroundColor DarkCyan
    Write-Host "  $text" -ForegroundColor Cyan
    Write-Host ('=' * 64) -ForegroundColor DarkCyan
}

function Write-Ok($text)   { Write-Host "  [OK]   $text" -ForegroundColor Green }
function Write-Warn($text) { Write-Host "  [!!]   $text" -ForegroundColor Yellow }
function Write-Err($text)  { Write-Host "  [ERR]  $text" -ForegroundColor Red }
function Write-Step($text) { Write-Host "  -> $text" -ForegroundColor Gray }

function Pause-If-Interactive {
    if (-not $NoPause -and $Action -eq 'menu') {
        Write-Host ''
        Read-Host 'Premi Invio per continuare' | Out-Null
    }
}

function Get-MissingTools([switch]$ForRun) {
    $missing = @()
    if (-not (Get-Command $py -ErrorAction SilentlyContinue)) { $missing += 'python' }
    if (-not (Test-Path $nasm)) { $missing += "nasm ($nasm)" }
    if (-not (Test-Path $gcc))  { $missing += "i686-elf-gcc ($gcc)" }
    if (-not (Test-Path $ld))   { $missing += "i686-elf-ld ($ld)" }
    if (-not (Test-Path $oc))   { $missing += "i686-elf-objcopy ($oc)" }
    if ($ForRun -and -not (Test-Path $qemu)) { $missing += "qemu ($qemu)" }
    return $missing
}

function Show-Status {
    Write-Host ''
    Write-Host "  Cartella : $root"
    if (Test-Path $disk) {
        $size = (Get-Item $disk).Length
        Write-Host ("  disk.img : presente ({0:N0} byte)" -f $size) -ForegroundColor Green
    } else {
        Write-Host '  disk.img : assente (esegui Build)' -ForegroundColor Yellow
    }
    $missing = Get-MissingTools
    if ($missing.Count -eq 0) {
        Write-Host '  strumenti: tutti presenti' -ForegroundColor Green
    } else {
        Write-Host ('  strumenti: mancano ' + ($missing -join ', ')) -ForegroundColor Yellow
    }
    if (-not (Test-Compiler) -and (Test-Binaries)) {
        Write-Host '  nota     : kernel gia compilato, Build puo comunque rifare disk.img' -ForegroundColor Yellow
    }
}

# ---------------------------------------------------------------- setup -----
function Invoke-Setup {
    Write-Title 'SETUP - controllo degli strumenti'
    $bad = 0
    Write-Step "python"
    if (Get-Command $py -ErrorAction SilentlyContinue) { Write-Ok 'python trovato' }
    else { Write-Err 'python non trovato nel PATH'; $bad++ }

    foreach ($pair in @(
        @('nasm', $nasm),
        @('i686-elf-gcc', $gcc),
        @('i686-elf-ld', $ld),
        @('i686-elf-objcopy', $oc),
        @('qemu', $qemu)
    )) {
        Write-Step $pair[0]
        if (Test-Path $pair[1]) { Write-Ok $pair[1] }
        else { Write-Err "manca $($pair[1])"; $bad++ }
    }

    Write-Step 'contenuto build/buildfiles'
    if (Test-Path $content) { Write-Ok $content }
    else { Write-Err "manca $content"; $bad++ }

    Write-Host ''
    if ($bad -eq 0) { Write-Ok 'Setup completato: puoi fare Build e Run.' }
    else { Write-Err "Setup incompleto: $bad problema/i." }
}

# --------------------------------------------------------------- /files -----
function Show-FilesDiff {
    if (-not (Test-Path $disk)) {
        Write-Warn 'disk.img non esiste: non c e nulla da confrontare.'
        return
    }
    Write-Title 'DIFFERENZE /files (disk.img  <->  build/buildfiles/files)'
    & $py (Join-Path $tools 'diskfiles.py') diff $disk (Join-Path $content 'files')
    if ($LASTEXITCODE -ne 0) { Write-Warn 'confronto non riuscito.' }
}

function Import-Files([string]$mode) {
    # mode: keep = specchio esatto dell'immagine (cancella gli extra host)
    #       merge = importa dall'immagine ma lascia anche i file host
    if ($mode -eq 'reset') { return }
    if (-not (Test-Path $disk)) {
        Write-Warn 'disk.img assente: /files parte dai valori predefiniti.'
        return
    }
    $pyArgs = @((Join-Path $tools 'diskfiles.py'), 'export', $disk, (Join-Path $content 'files'))
    if ($mode -eq 'keep') { $pyArgs += '--mirror' }
    & $py @pyArgs
    if ($LASTEXITCODE -ne 0) { throw 'import di /files fallito' }
}

function Ask-FilesMode {
    while ($true) {
        Write-Host ''
        Write-Host '  Come gestire /files (i file creati dentro l OS)?' -ForegroundColor Cyan
        Write-Host '    1) Mantieni quelli attuali dentro disk.img  (consigliato)'
        Write-Host '    2) Ripristina i file predefiniti            (azzera /files)'
        Write-Host '    3) Unisci: importa dall immagine + lascia i file host'
        Write-Host '    4) Mostra prima le differenze'
        Write-Host '    0) Annulla'
        $answer = Read-Host '  Scelta'
        switch ($answer) {
            '1' { return 'keep' }
            '2' { return 'reset' }
            '3' { return 'merge' }
            '4' { Show-FilesDiff }
            '0' { return 'cancel' }
            default { Write-Warn 'Scelta non valida.' }
        }
    }
}

# ---------------------------------------------------------------- build -----
function Test-Compiler {
    return ((Test-Path $gcc) -and (Test-Path $ld) -and (Test-Path $oc) -and (Test-Path $nasm))
}

function Test-Binaries {
    $files = @(
        'tools\boot-tools\stage1.bin',
        'tools\boot-tools\stage2.bin',
        'kernel\kernel.bin'
    )
    foreach ($f in $files) {
        if (-not (Test-Path (Join-Path $content $f))) { return $false }
    }
    return $true
}

function Invoke-Build([string]$filesMode) {
    Write-Title 'BUILD - ricreo disk.img'
    if ($filesMode -eq 'cancel') { Write-Warn 'Build annullata.'; return $false }

    Write-Step "gestione /files: $filesMode"
    Import-Files $filesMode

    if (-not (Get-Command $py -ErrorAction SilentlyContinue)) {
        Write-Err 'manca python: serve per creare disk.img.'
        Write-Warn 'Esegui Setup per vedere cosa installare.'
        return $false
    }

    if (Test-Compiler) {
        $script = Join-Path $tools 'build.ps1'
        & powershell -ExecutionPolicy Bypass -File $script
        if ($LASTEXITCODE -ne 0) {
            Write-Err 'Build fallita.'
            return $false
        }
    }
    elseif (Test-Binaries) {
        Write-Warn 'compilatore assente: riuso kernel.bin e i file di avvio gia compilati.'
        Write-Step 'ricreo solo disk.img con mkimage.py'
        & $py (Join-Path $tools 'mkimage.py') $disk
        if ($LASTEXITCODE -ne 0) {
            Write-Err 'creazione disk.img fallita.'
            return $false
        }
    }
    else {
        Write-Err 'mancano compilatore e binari gia compilati.'
        Write-Warn 'Esegui Setup e installa nasm + i686-elf-gcc/ld/objcopy.'
        return $false
    }

    Write-Ok 'disk.img ricreata.'
    return $true
}

# ------------------------------------------------------------------ run -----
function Invoke-Run {
    Write-Title 'RUN - avvio BrickOS in QEMU'
    if (-not (Test-Path $disk)) {
        Write-Err 'disk.img non esiste: esegui prima Build.'
        return
    }
    if (-not (Test-Path $qemu)) {
        Write-Err "manca QEMU: $qemu"
        return
    }
    Write-Step 'chiudi la finestra QEMU per tornare al menu'
    & $qemu -drive "file=$disk,format=raw,if=ide,index=0,media=disk" `
            -boot c -display sdl -m 128 `
            -monitor tcp:127.0.0.1:4446,server,nowait
}

# ----------------------------------------------------------------- menu -----
function Show-Menu {
    Write-Title 'BrickOS - menu principale'
    Show-Status
    Write-Host ''
    Write-Host '  1) Setup        controlla gli strumenti'
    Write-Host '  2) Build        ricrea disk.img (chiede cosa fare con /files)'
    Write-Host '  3) Run          avvia QEMU su disk.img'
    Write-Host '  4) Build + Run  ricrea e avvia subito'
    Write-Host '  5) Differenze   confronta /files di disk.img con l host'
    Write-Host '  0) Esci'
    Write-Host ''
}

function Start-Menu {
    while ($true) {
        Show-Menu
        $choice = Read-Host '  Scelta'
        switch ($choice) {
            '1' { Invoke-Setup; Pause-If-Interactive }
            '2' {
                $mode = Ask-FilesMode
                if (Invoke-Build $mode) { Pause-If-Interactive }
            }
            '3' { Invoke-Run; Pause-If-Interactive }
            '4' {
                $mode = Ask-FilesMode
                if (Invoke-Build $mode) { Invoke-Run }
                Pause-If-Interactive
            }
            '5' { Show-FilesDiff; Pause-If-Interactive }
            '0' { Write-Host '  Ciao.'; return }
            default { Write-Warn 'Scelta non valida.' }
        }
    }
}

# ---------------------------------------------------------------- avvio -----
if ($Action -eq 'menu') {
    Start-Menu
}
elseif ($Action -eq 'setup') {
    Invoke-Setup
}
elseif ($Action -eq 'build') {
    $ok = Invoke-Build $Files
    if (-not $ok) { exit 1 }
}
elseif ($Action -eq 'run') {
    Invoke-Run
}
elseif ($Action -eq 'build-run') {
    if (Invoke-Build $Files) { Invoke-Run }
}
