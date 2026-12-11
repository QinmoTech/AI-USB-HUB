# ============================================================================
#  build_boot.ps1 —— 编译 bootloader 与应用，并生成可烧写的 bin
#
#  产物：
#    build/boot/boot.bin   烧到 0x08000000（只烧一次）
#    build/app/app.bin     应用镜像，通过 bootloader 的 USB 接口上传
#
#  用法：
#    .\build_boot.ps1            # 两个都编译
#    .\build_boot.ps1 -Only app  # 只编译应用
#    .\build_boot.ps1 -Only boot # 只编译 bootloader
# ============================================================================
param(
    [string]$ToolchainBin = 'D:\esp\v6.0.2\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin',
    [ValidateSet('all','boot','app')]
    [string]$Only = 'all'
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

$gcc     = Join-Path $ToolchainBin 'riscv32-esp-elf-gcc.exe'
$objcopy = Join-Path $ToolchainBin 'riscv32-esp-elf-objcopy.exe'
$size    = Join-Path $ToolchainBin 'riscv32-esp-elf-size.exe'
if (-not (Test-Path $gcc)) { throw "找不到编译器：$gcc" }

$arch = @('-march=rv32imac_zicsr_zifencei', '-mabi=ilp32', '-std=gnu11')
$opt  = @('-Os', '-ffunction-sections', '-fdata-sections', '-Isrc', '-Isrc/usbd',
          '-Isrc/usbd/inc', '-Isrc/wch', '-Isrc/wch/inc', '-Isrc/boot')

# ---- 公共源文件（boot 和 app 都需要）----
$common = @(
    'src/wch/startup_ch32v20x_D6.S',
    'src/wch/debug.c', 'src/wch/syscalls_stub.c',
    'src/wch/ch32v20x_rcc.c', 'src/wch/ch32v20x_tim.c', 'src/wch/ch32v20x_gpio.c',
    'src/wch/ch32v20x_usart.c', 'src/wch/ch32v20x_misc.c',
    'src/wch/ch32v20x_exti.c', 'src/wch/ch32v20x_dma.c', 'src/wch/ch32v20x_flash.c',
    'src/clock.c', 'src/uart.c',
    'src/usbd/usb_core.c', 'src/usbd/usb_regs.c', 'src/usbd/usb_init.c',
    'src/usbd/usb_mem.c', 'src/usbd/usb_sil.c', 'src/usbd/usb_int.c',
    'src/usbd/usb_istr.c', 'src/usbd/hw_config.c',
    'src/usbd/usb_desc.c', 'src/usbd/usb_prop.c', 'src/usbd/usb_pwr.c'
)

# ---- bootloader 专属 ----
$bootSrc = @('src/boot/boot_main.c', 'src/boot/boot_endp.c', 'src/boot/boot_stubs.c')

# ---- 应用专属 ----
$appSrc = @('src/usbd/main_usbd.c', 'src/usbd/usb_endp.c', 'src/usbd/wch_uart.c')

function Build-Target($name, $sources, $ld, $outdir) {
    $bd = Join-Path $root $outdir
    New-Item -ItemType Directory -Force -Path $bd | Out-Null
    $objs = @()
    foreach ($s in $sources) {
        $full = Join-Path $root $s
        if (-not (Test-Path $full)) { throw "缺少源文件：$s" }
        $obj = Join-Path $bd (($s -replace '[\\/]', '_') -replace '\.(c|S)$', '.o')
        & $gcc @arch @opt -c $full -o $obj
        if ($LASTEXITCODE) { throw "$s 编译失败" }
        $objs += $obj
    }
    $elf = Join-Path $bd "$name.elf"
    & $gcc @arch @opt '-nostartfiles' '-Wl,--gc-sections' '-T' (Join-Path $root "link\$ld") @objs -o $elf
    if ($LASTEXITCODE) { throw "$name 链接失败" }
    & $objcopy -O binary $elf (Join-Path $bd "$name.bin")
    Write-Host "`n$name :" -ForegroundColor Green
    & $size $elf
    $bin = Get-Item (Join-Path $bd "$name.bin")
    "{0} = {1} 字节 ({2:N1} KB)" -f $bin.Name, $bin.Length, ($bin.Length / 1KB)
}

if ($Only -eq 'all' -or $Only -eq 'boot') {
    Write-Host '[bootloader]' -ForegroundColor Cyan
    Build-Target 'boot' ($common + $bootSrc) 'boot.ld' 'build/boot'
}
if ($Only -eq 'all' -or $Only -eq 'app') {
    Write-Host "`n[application]" -ForegroundColor Cyan
    Build-Target 'app' ($common + $appSrc) 'app.ld' 'build/app'
}
