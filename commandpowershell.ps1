$prog = "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"

$firmware = "C:\Users\mathi\Documents\GitHub\YOLO_N6\SOFTWARE\FSBL\Debug\Project-trusted.bin"

$loader = "C:\ST\STM32CubeIDE_2.1.1\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_2.2.400.202601091506\tools\bin\ExternalLoader\SOFTWARE_ExtMemLoader.stldr"

if (!(Test-Path $prog)) {
    throw "STM32CubeProgrammer introuvable : $prog"
}
if (!(Test-Path $firmware)) {
    throw "Firmware introuvable : $firmware"
}
if (!(Test-Path $loader)) {
    throw "Chargeur introuvable : $loader"
}

& $prog `
  -c port=SWD mode=HOTPLUG ap=1 freq=100 `
  -el $loader `
  -w $firmware 0x90000000 `
  -v

if ($LASTEXITCODE -ne 0) {
    throw "La programmation ou la vérification a échoué. Consulte les messages ci-dessus."
}