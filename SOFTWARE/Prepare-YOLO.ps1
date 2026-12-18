# CubeIDE calls one part per build. Run without -Part to package both.
param(
  [string]$Fsbl, [string]$App,
  [ValidateSet('Debug','Release')][string]$Configuration='Debug',
  [ValidateSet('All','FSBL','Appli','ExtMemLoader')][string]$Part='All',
  [string]$SigningTool
)
$ErrorActionPreference='Stop'
if (!$Fsbl) { $Fsbl=Join-Path $PSScriptRoot "FSBL\$Configuration\SOFTWARE_N6_AI_APP_FSBL.bin" }
if (!$App) { $App=Join-Path $PSScriptRoot "Appli\$Configuration\SOFTWARE_N6_AI_APP_Appli.bin" }
$dir=Join-Path $PSScriptRoot "Flash_YOLO\$Configuration"
[void][IO.Directory]::CreateDirectory($dir)
if ($Part -eq 'ExtMemLoader') {
  $elf=Join-Path $PSScriptRoot "ExtMemLoader\$Configuration\SOFTWARE_N6_AI_APP_ExtMemLoader.elf"
  Copy-Item -LiteralPath $elf -Destination "$dir\SOFTWARE_N6_AI_APP_ExtMemLoader.stldr" -Force -PassThru
  return
}
function Read-Payload($path,[uint32]$base,[uint32]$sp) {
  $data=[IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $path).Path)
  $pc=[BitConverter]::ToUInt32($data,4)
  if($data.Length -gt 0x3fc00 -or [BitConverter]::ToUInt32($data,0) -ne $sp -or !($pc -band 1) -or $pc -lt $base -or $pc -ge $base+$data.Length){throw "Check vectors and size: $path"}
  return ,$data
}

if ($Part -ne 'Appli') {
  $sign=$SigningTool
  if (!$sign) { $sign=Join-Path $env:ProgramFiles 'STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_SigningTool_CLI.exe' }
  if (!(Test-Path -LiteralPath $sign)) { throw 'SigningTool introuvable. Utiliser -SigningTool avec son chemin complet.' }
  $Fsbl=(Resolve-Path -LiteralPath $Fsbl).Path
  $boot=Read-Payload $Fsbl 0x34180400 0x34200000
  $target=Join-Path $dir 'FSBL-90000000.bin'
  $tmp=Join-Path $dir ('header-'+[guid]::NewGuid().ToString()+'.bin')
  try {
    & $sign -bin $Fsbl -nk -iv 0x00000000 -of 0x80000000 -la 0x34180000 -t fsbl -hv 2.3 -align -o $tmp
    if ($LASTEXITCODE -ne 0){throw 'SigningTool error'}
    $signed=[IO.File]::ReadAllBytes($tmp)
    if ($signed.Length -ne $boot.Length+1024 -or [BitConverter]::ToUInt32($signed,1028) -ne [BitConverter]::ToUInt32($boot,4)){throw 'Invalid FSBL header'}
    [IO.File]::WriteAllBytes($target,$signed)
  } finally {
    if(Test-Path -LiteralPath $tmp){Remove-Item -LiteralPath $tmp -Force}
  }

  Get-Item -LiteralPath $target
}
if ($Part -ne 'FSBL') {
  $code=Read-Payload $App 0x34000400 0x34180000
  # 0x400-byte local LRUN header, checked by BOOT_GetApplicationVectorTable.
  $image=New-Object byte[] (0x400+$code.Length)
  [uint32]$sum=0
  foreach ($byte in $code) { $sum += $byte }
  [BitConverter]::GetBytes([uint32]0x5041364e).CopyTo($image,0)
  [BitConverter]::GetBytes([uint32]$code.Length).CopyTo($image,4)
  [BitConverter]::GetBytes($sum).CopyTo($image,8)
  # L'image AXISRAM6 inclut aussi des activations. Copier le fichier entier.
  $raw=[IO.File]::ReadAllBytes((Join-Path $PSScriptRoot 'network_atonbuf.AXISRAM6.raw'))
  if ($raw.Length -ne 442576) {throw 'Verifier MODEL_BYTES et le placement du nouveau modele.'}
  [uint32]$modelSum=0
  foreach ($byte in $raw) {$modelSum+=$byte}
  [BitConverter]::GetBytes([uint32]$raw.Length).CopyTo($image,12)
  [BitConverter]::GetBytes($modelSum).CopyTo($image,16)
  $model=Join-Path $dir 'YOLO-90100000.bin'
  $code.CopyTo($image,0x400)

  $appli=Join-Path $dir 'Appli-90080000.bin'
  [IO.File]::WriteAllBytes($model,$raw)
  [IO.File]::WriteAllBytes($appli,$image)
  Get-Item -LiteralPath $appli,$model
}