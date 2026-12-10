param([string]$SoftwareRoot = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath($SoftwareRoot)
$fsbl = Join-Path $root 'FSBL'
if (!(Test-Path -LiteralPath (Join-Path $root 'SOFTWARE.ioc'))) { throw 'Not the SOFTWARE project root.' }
$utf8 = New-Object System.Text.UTF8Encoding($false)
function Save-IfChanged([string]$path, [string]$content) {
  if (!(Test-Path -LiteralPath $path) -or [IO.File]::ReadAllText($path) -cne $content) {
    [IO.File]::WriteAllText($path, $content, $utf8)
  }
}
# CubeMX copy-only-required-libraries omits RIF in this FSBL profile.
# Restore the unchanged SDK 1.3.0 source/header with their ST license notices.
foreach ($ext in @('c','h')) {
  $sub = if ($ext -eq 'c') {'Src'} else {'Inc'}
  $name = "stm32n6xx_hal_rif.$ext"
  $source = Join-Path $fsbl "Support/ST/$name"
  $target = Join-Path $root "Drivers/STM32N6xx_HAL_Driver/$sub/$name"
  Save-IfChanged $target ([IO.File]::ReadAllText($source))
}
$projectPath = Join-Path $fsbl '.project'
$projectText = [IO.File]::ReadAllText($projectPath)
$sources = @('Drivers/STM32N6xx_HAL_Driver/Src/stm32n6xx_hal_rif.c')
$dcd = 'Middlewares/ST/usbx/common/usbx_stm32_device_controllers'
$sources += Get-ChildItem -LiteralPath (Join-Path $root $dcd) -Filter '*.c' | ForEach-Object { "$dcd/$($_.Name)" }
foreach ($source in $sources) {
  $uri = "PARENT-1-PROJECT_LOC/$source"
  if (!$projectText.Contains("<locationURI>$uri</locationURI>")) {
    $folder = if ($source.StartsWith('Drivers/')) {'Drivers/STM32N6xx_HAL_Driver'} else {'Middlewares/ST/usbx'}
    $name = [IO.Path]::GetFileName($source)
    $link = "<link><name>$folder/$name</name><type>1</type><locationURI>$uri</locationURI></link>"
    $projectText = $projectText.Replace('</linkedResources>', "$link`n</linkedResources>")
  }
}
Save-IfChanged $projectPath $projectText
# Keep the generator-owned linker untouched. Select the application-owned one.
$cprojectPath = Join-Path $fsbl '.cproject'
$cprojectText = [IO.File]::ReadAllText($cprojectPath)
$cprojectText = [regex]::Replace($cprojectText, '(superClass="com\.st\.stm32cube\.ide\.mcu\.gnu\.managedbuild\.tool\.c\.linker\.option\.script"\s+value=")[^"]*(")', '${1}${workspace_loc:/${ProjName}/webcam_ram.ld}${2}')
if (!$cprojectText.Contains('/webcam_ram.ld}')) {throw 'Cannot select webcam_ram.ld in CubeIDE settings.'}
Save-IfChanged $cprojectPath $cprojectText
# Fail instead of producing a silently broken webcam when USER CODE was discarded.
$checks = @{
 'Core/Src/main.c' = 'Webcam_AppRun('
 'Core/Src/stm32n6xx_hal_msp.c' = 'Webcam_USBPhyPrepare();'
 'Core/Inc/stm32n6xx_hal_conf.h' = '#define HAL_RIF_MODULE_ENABLED'
 'USBX/App/app_usbx_device.c' = '#define USBD_Get_Device_Framework_Speed WebcamUSB_Get_Device_Framework_Speed'
 'USBX/App/ux_device_video.c' = 'WebcamUVC_StreamRequest(video_stream, transfer)'
 'USBX/App/app_usbx.h' = 'WEBCAM_USB_POOL_BYTES'
 'USBX/App/app_usbx.c' = 'time_tick = HAL_GetTick();'
}
foreach ($entry in $checks.GetEnumerator()) {
  if (![IO.File]::ReadAllText((Join-Path $fsbl $entry.Key)).Contains($entry.Value)) {
    throw "Missing webcam USER CODE hook in $($entry.Key). Restore the versioned file; keep USER CODE enabled."
  }
}
Write-Output 'Webcam: USER CODE hooks, RIF/DCD links and dedicated RAM linker ready.'
