# Webcam OV5647 : FSBL RAM compatible CubeMX

La version precedente fonctionnait sur la carte. Cette restructuration a ete regeneree avec CubeMX puis compilee ; la video reste a revalider sur le materiel.

## Organisation

`main.c` reste genere. Son bloc USER CODE 1 appelle `Webcam_AppRun` lorsque `WEBCAM_FSBL_APP=1` (defaut dans `webcam_config.h`). Cette fonction ne revient pas : le chemin de boot externe genere plus bas n'est pas execute.

`webcam_app.c` appelle une fois chacune les fonctions generees SystemClock_Config, MX_GPIO_Init, MX_I2C3_Init, MX_DCMIPP_Init, MX_USB1_OTG_HS_PCD_Init et MX_USBX_Init. Aucun corps d'initialisation materielle n'est recopie.

- `camera_webcam.c` : pilote OV5647 fonctionnel, ISP, buffers et complements SRAM/RIF.
- `webcam_uvc.c` : requetes et paquets UVC ; raccordement par les zones USER CODE de ux_device_video.c.
- `webcam_descriptors.c` : descripteurs UVC fonctionnels, selectionnes par des macros locales dans app_usbx_device.c. Le fichier de descripteurs genere reste intact.
- MSP USB : complement USER CODE pour FSEL=2 du PHY, avant son activation generee ; aucun second HAL_PCD_Init.
- `webcam_ram.ld` : linker applicatif distinct du linker genere.
- `tools/AfterGenerate.ps1` : selection du linker et restauration des liens DCD/RIF omis par ce profil CubeMX. Les copies RIF de Support/ST proviennent du SDK 1.3.0 et conservent leur licence.

WEBCAM_FSBL_APP=0 n'est pas un mode flash valide : seule la valeur 1 est testee ici.

## CubeMX : reglages enregistres dans SOFTWARE.ioc

| Element | Reglage a conserver |
|---|---|
| Code Generator | Keep User Code actif ; Delete previously generated files desactive |
| RCC | HSE Crystal/Ceramic Resonator 48 MHz ; CPU sur HSI/PLL |
| USB OTG1 | Device HS, PHY integre, HSE/2 = 24 MHz ; interruption active |
| USBX | Standalone, Device Video |
| I2C3 | PA8/PA9, HSI 64 MHz, timing 0x10707DBC |
| CSI | Deux lanes, VC0, RAW10, PHY 450 ; horloge 20 MHz |
| DCMIPP | PIPE1 YUV422 un buffer, pitch 640 octets ; 200 MHz ; interruptions actives |
| FSBL | Pile 0x4000 |
| RIF OTG1 | CID1 ; attributs FSBL completes par l'application |

Le quartz HSE est utilise par ce profil USB, meme si le CPU utilise HSI. L'horloge du module camera est distincte.

## Regenerer et compiler

1. Conserver les zones USER CODE et les fichiers applicatifs versionnes ; regenerer avec STM32Cube_FW_N6_V1.3.0.
2. Executer `after-generate.bat` dans SOFTWARE avant le build CubeIDE. Son chemin est renseigne dans Project Manager / User Actions / After Generate ; le remettre a jour si le projet est deplace. L'appel automatique n'est pas garanti dans tous les modes de lancement CubeMX : l'execution manuelle permet de verifier le resultat.
3. Le script doit afficher `Webcam: USER CODE hooks, RIF/DCD links and dedicated RAM linker ready.` Il echoue si un raccordement USER CODE manque.
4. Rafraichir FSBL dans CubeIDE puis Clean / Build. Debug et Release utilisent le linker applicatif.

Le build portable execute automatiquement ce meme script avant compilation :

```powershell
node .\FSBL\build-webcam.cjs 'C:\chemin\bin\arm-none-eabi-gcc.exe'
```

Il produit `FSBL/WebcamDebug/SOFTWARE_FSBL_WEBCAM.elf`. Node.js, PowerShell et une toolchain Arm GNU sont necessaires. Revoir les complements ST si le SDK change.

## Tester

1. Garder le mode de boot de developpement et ST-LINK utilises precedemment.
2. Charger le nouvel ELF en RAM avec `SOFTWARE_FSBL Webcam RAM.launch`. Cette configuration utilise WebcamDebug : un build CubeIDE ordinaire ne met pas cet ELF a jour. Reconstruire avec le script, ou selectionner explicitement l'ELF Debug produit par CubeIDE.
3. Executer, connecter OTG1 au PC puis ouvrir Camera Windows ou OBS : 320x240 YUY2, cible 15 images/s en HS.
4. Verifier webcam_startup_stage=4, webcam_diag.error=0, sensor_id=0x5647, ram_test_ok=1 et frames_captured croissant. Avec la video ouverte : usb_active=1 et streaming=1.
5. webcam_test_pattern=1 active la mire, 0 la camera. Apres une erreur camera fatale, recharger le programme.

Erreur 13 : ecart de configuration HSE/frequences I2C-CSI-DCMIPP/format-pitch PIPE1. Erreur 12 : test SRAM en echec. Les anciens diagnostics sont conserves.

## Memoire et suite flash

Entree 640x480 RAW10, sortie ISP 320x240 YUY2. Deux images de 153600 octets, soit 300 Kio, en SRAM3 a 0x34200000 (NOLOAD). Code a 0x34180400, donnees a 0x341C0000 : le segment ROM est aussi de la SRAM. D-cache desactive, I-cache actif. Pool USBX 64 Kio, huit buffers de paquets ; cible HS 15 images/s, FS 4 images/s.

Dimensions, cadence et descripteurs doivent evoluer ensemble ; une assertion interdit de modifier seulement les macros de resolution/cadence. Les tables capteur et le traitement des images fonctionnels sont conserves.

Aucune programmation flash effectuee. Apres validation RAM, traiter separement le loader Macronix, le format de boot/signe et le chargement depuis la flash. L'ELF RAM ne peut pas simplement etre depose a une adresse XSPI en supposant qu'il demarrera.
