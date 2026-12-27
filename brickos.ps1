# ============================================================================
# brickos.ps1 - menu unico per BrickOS: Setup / Build / Run
# ============================================================================
# Questo e' il file da lanciare. Fa tutto lui:
#   Setup   controlla gli strumenti e INSTALLA quelli che mancano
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
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$root    = $PSScriptRoot
$content = Join-Path $root 'build\local.os.build.files'
$tools   = Join-Path $root 'build\local.os.build.tools'
$disk    = Join-Path $root 'disk.img'
$tmp     = Join-Path $env:TEMP 'opencode'

# Percorsi di nasm/gcc/ld/objcopy/qemu/python.
. (Join-Path $tools 'toolpaths.ps1')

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

function Test-Python {
    if ($py -and $py -ne 'python' -and (Test-Path $py)) { return $true }
    return [bool](Get-Command 'python' -ErrorAction SilentlyContinue)
}

function Get-MissingTools([switch]$ForRun) {
    $missing = @()
    if (-not (Test-Python)) { $missing += 'python' }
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
function Invoke-Download($url, $dest) {
    Write-Step "scarico $url"
    # curl.exe riprende il file interrotto: su 930 MB e' la differenza tra
    # rifare tutto e ripartire da dove si era fermati.
    $curl = Join-Path $env:SystemRoot 'System32\curl.exe'
    if (Test-Path $curl) {
        $curlArgs = @('-L', '--fail', '--retry', '5', '--retry-delay', '3', '-o', $dest)
        $resume = Test-Path $dest
        if ($resume) { $curlArgs += @('-C', '-') }
        & $curl @curlArgs $url
        if ($LASTEXITCODE -eq 0) { return }
        if (-not $resume) { throw "download fallito: $url" }
        # Il file parziale non e' ripartibile (server senza range): riparto da zero.
        Write-Warn 'ripartenza non riuscita: riscarico il file da zero'
        Remove-Item $dest -Force -ErrorAction SilentlyContinue
        & $curl @('-L', '--fail', '--retry', '5', '--retry-delay', '3', '-o', $dest) $url
        if ($LASTEXITCODE -ne 0) { throw "download fallito: $url" }
        return
    }
    $old = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        Invoke-WebRequest -Uri $url -OutFile $dest -UseBasicParsing
    } finally {
        $ProgressPreference = $old
    }
}

function Expand-Zip($zip, $dest) {
    New-Item -ItemType Directory -Force $dest | Out-Null
    Write-Step "estraggo in $dest"
    if (Get-Command tar -ErrorAction SilentlyContinue) {
        & tar -xf $zip -C $dest
        if ($LASTEXITCODE -ne 0) { throw "estrazione fallita: $zip" }
    } else {
        Expand-Archive -Path $zip -DestinationPath $dest -Force
    }
}

function Install-Python {
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Write-Err 'winget non c e: installa Python da https://www.python.org/downloads/'
        return
    }
    Write-Step 'installo Python 3.12 con winget (puo chiedere conferma)'
    & winget install --id Python.Python.3.12 -e --silent --disable-interactivity `
        --accept-source-agreements --accept-package-agreements
    if ($LASTEXITCODE -ne 0) { Write-Warn "winget ha risposto ${LASTEXITCODE}: controlla a mano" }
}

function Install-Nasm {
    $zip = Join-Path $tmp 'nasm-3.02-win64.zip'
    Invoke-Download 'https://www.nasm.us/pub/nasm/releasebuilds/3.02/win64/nasm-3.02-win64.zip' $zip
    Expand-Zip $zip (Join-Path $tmp 'nasm')
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
}

function Install-Toolchain {
    $zip = Join-Path $tmp 'i686-elf-tools-windows.zip'
    Write-Warn 'il pacchetto i686-elf-tools pesa circa 930 MB: la prima volta richiede tempo'
    Invoke-Download 'https://github.com/lordmilko/i686-elf-tools/releases/download/15.2.0/i686-elf-tools-windows.zip' $zip
    Expand-Zip $zip (Join-Path $tmp 'i686-elf-tools')
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
}

function Install-Qemu {
    # QEMU si installa solo con i privilegi di amministratore: Windows mostra
    # la sua finestra e l'utente deve accettare. Con winget scarichiamo prima
    # il pacchetto (hash verificato) e poi lanciamo l'installer in modo silenzioso.
    $download = Join-Path $tmp 'qemu-dl'
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        Write-Step 'scarico QEMU con winget (hash verificato)'
        & winget download --id SoftwareFreedomConservancy.QEMU -e `
            --disable-interactivity --accept-source-agreements --accept-package-agreements `
            -d $download
        $exe = Get-ChildItem $download -Filter '*.exe' -ErrorAction SilentlyContinue |
               Select-Object -First 1 -ExpandProperty FullName
        if ($exe) {
            Write-Step 'installo QEMU: accetta la finestra di Windows che chiede il permesso'
            $p = Start-Process -FilePath $exe -ArgumentList '/S' -Verb RunAs -PassThru -Wait
            if ($p.ExitCode -ne 0) { Write-Warn "installer QEMU: codice $($p.ExitCode)" }
            return
        }
        Write-Warn 'winget non ha scaricato QEMU'
    }
    Write-Err 'QEMU non installato automaticamente.'
    Write-Warn 'Scarica il programma di installazione da https://qemu.weilnetz.de/w64/'
    Write-Warn 'e riapri PowerShell. Serve per il comando Run.'
}

function Invoke-Setup {
    Write-Title 'SETUP - installo cio che manca'
    New-Item -ItemType Directory -Force $tmp | Out-Null

    # Python serve a mkimage.py e gen_isr.py.
    Write-Step 'python'
    if (Test-Python) {
        Write-Ok "python: $py"
    } else {
        Install-Python
        . (Join-Path $tools 'toolpaths.ps1')     # rilegge i percorsi
        if (Test-Python) { Write-Ok "python: $py" }
        else { Write-Err 'python ancora assente: chiudi e riapri PowerShell, poi Setup di nuovo' }
    }

    # NASM assembla stage1, stage2, start.asm e gli stub degli interrupt.
    Write-Step 'nasm'
    if (Test-Path $nasm) {
        Write-Ok $nasm
    } else {
        try {
            Install-Nasm
            . (Join-Path $tools 'toolpaths.ps1')
            if (Test-Path $nasm) { Write-Ok $nasm } else { Write-Err "nasm non trovato dopo l installazione" }
        } catch { Write-Err "installazione nasm fallita: $($_.Exception.Message)" }
    }

    # La toolchain i686-elf produce un kernel a 32 bit senza librerie.
    Write-Step 'i686-elf-gcc / ld / objcopy'
    if ((Test-Path $gcc) -and (Test-Path $ld) -and (Test-Path $oc)) {
        Write-Ok $gcc
    } else {
        try {
            Install-Toolchain
            . (Join-Path $tools 'toolpaths.ps1')
            if (Test-Path $gcc) { Write-Ok $gcc }
            else { Write-Err 'toolchain non trovata dopo l installazione' }
        } catch { Write-Err "installazione toolchain fallita: $($_.Exception.Message)" }
    }

    # QEMU serve solo per Run, ma senza non si vede l'OS.
    Write-Step 'qemu'
    if (Test-Path $qemu) {
        Write-Ok $qemu
    } else {
        try {
            Install-Qemu
            . (Join-Path $tools 'toolpaths.ps1')
            if (Test-Path $qemu) { Write-Ok $qemu }
            else {
                Write-Warn 'QEMU non trovato automaticamente.'
                Write-Warn 'Installa da https://qemu.weilnetz.de/w64/ e riapri PowerShell.'
            }
        } catch { Write-Err "installazione QEMU fallita: $($_.Exception.Message)" }
    }

    Write-Step 'contenuto build/local.os.build.files'
    if (Test-Path $content) { Write-Ok $content } else { Write-Err "manca $content" }

    Write-Host ''
    $missing = Get-MissingTools -ForRun
    if ($missing.Count -eq 0) {
        Write-Ok 'Setup completato: puoi fare Build e Run.'
    } else {
        Write-Warn ('Restano da sistemare: ' + ($missing -join ', '))
        Write-Warn 'Rilancia Setup dopo aver installato i pezzi mancanti.'
    }
}

# --------------------------------------------------------------- /files -----
function Show-FilesDiff {
    if (-not (Test-Path $disk)) {
        Write-Warn 'disk.img non esiste: non c e nulla da confrontare.'
        return
    }
    Write-Title 'DIFFERENZE /files (disk.img  <->  build/local.os.build.files/files)'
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

    if (-not (Test-Python)) {
        Write-Err 'manca python: serve per creare disk.img.'
        Write-Warn 'Esegui Setup per installarlo.'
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
        Write-Warn 'Esegui Setup: installa nasm + i686-elf-gcc/ld/objcopy.'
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
        Write-Warn 'Esegui Setup per installarlo.'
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
    Write-Host '  1) Setup        installa gli strumenti mancanti'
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
