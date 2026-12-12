# ============================================================================
# build.ps1 — compila il kernel e ricrea disk.img (raw)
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
# ============================================================================
param([switch]$Run)

$ErrorActionPreference = 'Stop'

$root    = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)   # .../BrickOS
$content = Join-Path $root 'build\buildfiles'                      # cosa entra nell'OS
$tools   = Join-Path $root 'build\os.build.tools'
$tmp     = Join-Path $env:TEMP 'opencode'

$gcc  = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-gcc.exe'
$ld   = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-ld.exe'
$oc   = Join-Path $tmp 'i686-elf-tools\bin\i686-elf-objcopy.exe'
$nasm = Join-Path $tmp 'nasm\nasm-3.02\nasm.exe'
$qemu = Join-Path $tmp 'qemu\qemu-portable\qemu-system-x86_64.exe'
$py   = 'python'

if (-not (Test-Path $content)) { throw "manca $content" }

Set-Location $root

# --- bootloader: per ora solo stage1/stage2, il loader verra' dopo ----------
& $nasm -f bin -o "$content\tools\boot-tools\stage1.bin" "$content\tools\boot-tools\stage1.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm stage1 fallito' }
& $nasm -f bin -o "$content\tools\boot-tools\stage2.bin" "$content\tools\boot-tools\stage2.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm stage2 fallito' }

# --- kernel -----------------------------------------------------------------
Remove-Item "$content\kernel\*.o", "$content\kernel\kernel.elf", "$content\kernel\kernel.bin" -ErrorAction SilentlyContinue
& $py (Join-Path $tools 'gen_isr.py')
if ($LASTEXITCODE -ne 0) { throw 'gen_isr fallito' }

& $nasm -f elf32 -o "$content\kernel\start.o" "$content\kernel\start.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm start fallito' }
& $nasm -f elf32 -o "$content\kernel\isr_stubs.o" "$content\kernel\isr.asm"
if ($LASTEXITCODE -ne 0) { throw 'nasm isr fallito' }

$names = @(
    'kernel', 'isr', 'vga', 'string', 'gdt', 'idt',
    'pic', 'timer', 'keyboard', 'ata', 'fs', 'shell'
)

$objects = @("$content\kernel\start.o", "$content\kernel\isr_stubs.o")
foreach ($name in $names) {
    $src = "$content\kernel\$name.c"
    $obj = "$content\kernel\$name.o"
    Write-Host "CC  kernel\$name.c"
    & $gcc -std=c11 -ffreestanding -fno-pic -fno-stack-protector `
           -Wall -Wextra -O2 -fno-builtin -c $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compilazione fallita: $name.c" }
    $objects += $obj
}

& $ld -m elf_i386 -T "$content\kernel\link.ld" -o "$content\kernel\kernel.elf" @objects
if ($LASTEXITCODE -ne 0) { throw 'link fallito' }
& $oc -O binary "$content\kernel\kernel.elf" "$content\kernel\kernel.bin"
if ($LASTEXITCODE -ne 0) { throw 'objcopy fallito' }

# --- immagine raw: cio' che include.txt dice di mettere dentro l'OS ----------
& $py (Join-Path $tools 'mkimage.py') (Join-Path $root 'disk.img')
if ($LASTEXITCODE -ne 0) { throw 'mkimage fallito' }

Get-Item "$content\tools\boot-tools\stage1.bin", "$content\tools\boot-tools\stage2.bin", `
         "$content\kernel\kernel.bin", (Join-Path $root 'disk.img') |
    Select-Object Name, Length | Format-Table -AutoSize

if ($Run) {
    & $qemu -drive "file=$root\disk.img,format=raw,if=ide,index=0,media=disk" `
            -boot c -display sdl -m 128 `
            -monitor tcp:127.0.0.1:4446,server,nowait
}
