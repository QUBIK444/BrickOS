# ============================================================================
# build.ps1 - compila il kernel e ricrea disk.img (raw)
# ============================================================================
# Di solito NON si lancia a mano: usa brickos.ps1 nella cartella BrickOS,
# che offre il menu Setup / Build / Run e gestisce /files.
#
# Uso diretto (per debugging):
#   powershell -ExecutionPolicy Bypass -File build\os.build.tools\build.ps1
#   powershell -ExecutionPolicy Bypass -File build\os.build.tools\build.ps1 -Run
#
# Albero:
#   BrickOS/build/buildfiles/   CONTENT: kernel, tools, files, docs, ...
#   BrickOS/build/os.build.tools/   script
#   BrickOS/disk.img            immagine prodotta
#
# Il kernel e' diviso per aree (avvio, schermo, interrupt, ...). Ogni
# cartella e' anche un percorso di include: dentro i .c si scrive
# #include "vga.h" senza indicare la cartella.
# ============================================================================
param([switch]$Run)

$ErrorActionPreference = 'Stop'

$root    = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)   # .../BrickOS
$content = Join-Path $root 'build\buildfiles'                      # cosa entra nell'OS
$tools   = Join-Path $root 'build\os.build.tools'

# Percorsi di nasm/gcc/ld/objcopy/qemu/python (unica fonte di verita').
. (Join-Path $tools 'toolpaths.ps1')

if (-not (Test-Path $content)) { throw "manca $content" }
if (-not (Test-Path $nasm))    { throw "manca nasm: esegui prima Setup (brickos.ps1)" }
if (-not (Test-Path $gcc))     { throw "manca i686-elf-gcc: esegui prima Setup (brickos.ps1)" }

Set-Location $root

$kernel = Join-Path $content 'kernel'

# --- bootloader: per ora solo stage1/stage2, il loader verra' dopo ----------
& $nasm -f bin -o "$content\tools\boot-tools\stage1.bin" "$content\tools\boot-tools\stage1.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm stage1 fallito' }
& $nasm -f bin -o "$content\tools\boot-tools\stage2.bin" "$content\tools\boot-tools\stage2.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm stage2 fallito' }

# --- kernel -----------------------------------------------------------------
# Pulizia dei prodotti vecchi ovunque nell'albero.
Get-ChildItem $kernel -Recurse -File |
    Where-Object { $_.Extension -in '.o', '.elf' } |
    Remove-Item -Force
Remove-Item "$kernel\kernel.bin" -Force -ErrorAction SilentlyContinue

& $py (Join-Path $tools 'gen_isr.py')
if ($LASTEXITCODE -ne 0) { throw 'gen_isr fallito' }

& $nasm -f elf32 -o "$kernel\avvio\start.o" "$kernel\avvio\start.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm start fallito' }
& $nasm -f elf32 -o "$kernel\interrupt\isr_stubs.o" "$kernel\interrupt\isr_stubs.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm isr fallito' }

# Ogni cartella e' un percorso di include.
$dirs = @('avvio', 'comune', 'schermo', 'memoria', 'interrupt',
          'tastiera', 'disco', 'file', 'shell')
$incs = $dirs | ForEach-Object { "-I$kernel\$_" }

# cartella, nome del sorgente (senza .c)
$sources = @(
    @('avvio',     'kernel'),
    @('comune',    'string'),
    @('schermo',   'vga'),
    @('memoria',   'gdt'),
    @('interrupt', 'idt'),
    @('interrupt', 'isr'),
    @('interrupt', 'pic'),
    @('interrupt', 'timer'),
    @('tastiera',  'keyboard'),
    @('disco',     'ata'),
    @('file',      'fs'),
    @('shell',     'shell')
)

$objects = @("$kernel\avvio\start.o", "$kernel\interrupt\isr_stubs.o")
foreach ($item in $sources) {
    $dir = $item[0]
    $name = $item[1]
    $src = "$kernel\$dir\$name.c"
    $obj = "$kernel\$dir\$name.o"
    Write-Host "CC  kernel\$dir\$name.c"
    & $gcc -std=c11 -ffreestanding -fno-pic -fno-stack-protector `
           -Wall -Wextra -O2 -fno-builtin @incs -c $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compilazione fallita: $dir\$name.c" }
    $objects += $obj
}

& $ld -m elf_i386 --no-warn-rwx-segments -T "$kernel\link.ld" -o "$kernel\kernel.elf" @objects
if ($LASTEXITCODE -ne 0) { throw 'link fallito' }
& $oc -O binary "$kernel\kernel.elf" "$kernel\kernel.bin"
if ($LASTEXITCODE -ne 0) { throw 'objcopy fallito' }

# --- immagine raw: cio' che include.txt dice di mettere dentro l'OS ----------
& $py (Join-Path $tools 'mkimage.py') (Join-Path $root 'disk.img')
if ($LASTEXITCODE -ne 0) { throw 'mkimage fallito' }

Get-Item "$content\tools\boot-tools\stage1.bin", "$content\tools\boot-tools\stage2.bin", `
         "$kernel\kernel.bin", (Join-Path $root 'disk.img') |
    Select-Object Name, Length | Format-Table -AutoSize

if ($Run) {
    if (-not (Test-Path $qemu)) { throw 'manca QEMU: esegui Setup (brickos.ps1)' }
    & $qemu -drive "file=$root\disk.img,format=raw,if=ide,index=0,media=disk" `
            -boot c -display sdl -m 128 `
            -monitor tcp:127.0.0.1:4446,server,nowait
}
