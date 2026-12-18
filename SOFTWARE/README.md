# STM32N657 — démarrage, caméra IMX219 et détection de personnes

Le point d’entrée pour suivre une image est [Camera_AppTask](Appli/Core/Src/camera_app.c). Le démarrage autonome se lit dans [FSBL/main.c](FSBL/Core/Src/main.c). Les chemins des tableaux partent de SOFTWARE. Les modules C sont accompagnés de leur en-tête dans Core/Inc lorsque celui-ci existe. Ce guide décrit le code de la carte. Les bibliothèques génériques de Drivers et Middlewares restent documentées par leurs fournisseurs.

## Construire et programmer

Importer le dossier contenant le .ioc dans CubeIDE avec la recherche des projets imbriqués. Le projet parent contient FSBL, Appli et ExtMemLoader. La copie du Bureau et celle du dépôt ont les mêmes noms Eclipse. Utiliser un workspace séparé pour éviter de modifier la mauvaise copie. Après une régénération, vérifier le linker LRUN, les appels post-build et les attributs RIF.

- **SOFTWARE_N6_AI_APP.ioc** conserve les réglages CubeMX. Les fichiers .project, .cproject, .settings et .mxproject décrivent les cibles, les liens vers les pilotes et les options de génération.
- **Model/** contient le modèle ST YOLO LC mono-classe quantifié et sa licence. **network_atonbuf.AXISRAM6.raw** est l’image binaire du pool généré, incluant la place éventuelle des activations. Ne pas flasher le fichier TFLite brut.
- **Appli/makefile.defs** ajoute la bibliothèque Neural-ART si CubeIDE ne l’a pas inscrite. **Appli/makefile.targets** et **FSBL/makefile.targets** lancent [Prepare-YOLO.ps1](Prepare-YOLO.ps1) sur le binaire de chaque cible. Le post-build du loader appelle le même script avec -Part ExtMemLoader.
- **Prepare-YOLO.ps1** valide la pile et le vecteur de reset avec Read-Payload. Le script appelle STM32 SigningTool avec -nk et un en-tête 2.3 pour le FSBL, construit l’en-tête local N6AP et copie le pool du modèle. La somme des octets détecte des erreurs accidentelles. Elle ne constitue pas une authentification.
- Les sorties vont dans **Flash_YOLO/Debug** ou **Flash_YOLO/Release**. Ces dossiers sont ignorés par Git. Compiler chaque cible de la configuration choisie. Le loader est un ELF renommé en .stldr pour CubeProgrammer. Il s’exécute en SRAM pendant la programmation. Il ne fait pas partie des trois images à écrire et le script ne remplace pas automatiquement le loader installé dans Program Files.

| Image | Adresse de programmation | Destination au démarrage |
|---|---|---|
| FSBL-90000000.bin | 0x90000000 | La BootROM charge le FSBL à 0x34180000. Vecteurs à 0x34180400. |
| Appli-90080000.bin | 0x90080000 | Le FSBL copie N6AP et le code à 0x34000000. Vecteurs à 0x34000400. |
| YOLO-90100000.bin | 0x90100000 | L’application copie 442 576 octets à 0x34350000 dans AXISRAM6. |

Le format N6AP réserve 1 024 octets avant le code. Les cinq premiers mots de 32 bits contiennent le marqueur 0x5041364E, la taille du code, sa somme, la taille du modèle et sa somme. Un changement de modèle implique de régénérer le réseau, le pool, les constantes et les deux images application et modèle ensemble.

## FSBL

| Fichier | Fonctions et responsabilités |
|---|---|
| Core/Startup/startup_stm32n657i0hxq_fsbl.s | Reset_Handler exécute la séquence de démarrage, initialise les sections C et appelle main. La table de vecteurs associe les exceptions aux gestionnaires. |
| Core/Src/system_stm32n6xx_fsbl.c | SystemInit prépare le cœur et les vecteurs. SystemCoreClockUpdate recalcule la fréquence CPU à partir de RCC. |
| [Core/Src/main.c](FSBL/Core/Src/main.c) | main appelle HAL_Init, SystemClock_Config, MX_GPIO_Init, MX_HPDMA1_Init, MX_XSPI1_Init, SystemIsolation_Config et MX_EXTMEM_MANAGER_Init. Après 350 ms de délai volontaire il appelle BOOT_Application. |
| main.c | SystemClock_Config règle le SMPS, le niveau de tension 0, les oscillateurs, les PLL et les diviseurs. SystemIsolation_Config active les banques de SRAM et le NPU, configure RIMU, RISUP, RISAF et les canaux DMA. Le DCMIPP et OTG1 sont CID2. Les copies DMA et le NPU utilisent CID1. |
| main.c | BOOT_GetApplicationSize remplace le point d’extension faible de ST. Il valide l’adresse mappée, le marqueur et la taille, copie le code et son en-tête par HPDMA13 puis renvoie zéro octet restant pour éviter la boucle de copie CPU. Ce comportement dépend de la version de stm32_boot_lrun.c. |
| main.c | BOOT_GetApplicationVectorTable valide à nouveau le contenu en SRAM, sa somme, la pile et l’adresse Thumb du Reset_Handler. Il renvoie 0x34000400. Error_Handler appelle Led_Error. assert_failed est le crochet optionnel des assertions HAL. |
| gpio.c | MX_GPIO_Init configure les sorties de la LED. La version copiée écrit initialement les trois sorties à zéro. Avec une anode commune, les trois couleurs sont donc actives. Le commentaire évoquant le jaune ne suffit pas à sélectionner cette couleur. |
| hpdma.c | MX_HPDMA1_Init configure notamment le canal 13 de copie mémoire et le canal 12 de la caméra. Le nombre de répétitions est rechargé pour chaque transfert. |
| xspi.c et xspim.c | MX_XSPI1_Init configure la Macronix et le routage via HAL_XSPIM_Config. Le noyau est à 200 MHz, le prescaler initial à 7, soit 25 MHz, et CS reste haut 4 cycles. HAL_XSPI_MspInit et HAL_XSPI_MspDeInit gèrent les broches et horloges. MX_XSPIM_Init est vide ici. |
| extmem_manager.c et stm32_extmem_conf.h | MX_EXTMEM_MANAGER_Init renseigne le descripteur NOR SFDP sur huit lignes. InitNorChecked conserve le résultat de l’unique EXTMEM_Init dans flash_init_status. Le fichier de configuration fixe l’offset LRUN à 0x80000 et l’espace maximal à 256 Kio. |
| [Middleware LRUN](Middlewares/ST/STM32_ExtMem_Manager/boot/stm32_boot_lrun.c) | BOOT_Application enchaîne MapMemory, CopyApplication puis JumpToApplication. Le dernier suspend le tick, règle VTOR et MSP, puis saute dans le code de l’application. |
| STM32N657I0HXQ_AXISRAM2_fsbl.ld | Le linker place le code à 0x34180400 et la RAM du FSBL à 0x341C0000. Le fichier .launch sélectionne le FSBL en debug. |

### Fichiers communs

- [boot_led.h](boot_led.h) contient Led_Set, qui inverse les niveaux pour l’anode commune, et Led_Error, qui fait clignoter le rouge à environ 10 Hz sans dépendre des interruptions.
- [flash_dma.h](flash_dma.h) contient FlashDMA_Copy. Les adresses sont alignées sur huit octets. Chaque transfert utilise jusqu’à huit blocs de 32 Kio. La fin est traitée par blocs plus petits puis par le CPU pour les zéro à sept derniers octets. La fonction gère le cache si nécessaire et attend la fin de chaque transfert. Elle ne sert qu’au chargement des données au démarrage dans cette copie.
- **stm32n6xx_hal_msp.c** contient HAL_MspInit, notamment l’activation de VDDIO3 à 1,8 V. **stm32n6xx_hal_conf.h** sélectionne les modules HAL et les constantes. **main.h** porte les broches et déclarations communes. **partition_stm32n657xx.h** décrit les paramètres de partitionnement de sécurité.
- **stm32n6xx_it.c/.h** regroupe NMI_Handler, HardFault_Handler, MemManage_Handler, BusFault_Handler, UsageFault_Handler, SecureFault_Handler, SVC_Handler, DebugMon_Handler, PendSV_Handler et SysTick_Handler. Le dernier appelle HAL_IncTick. L’application ajoute les IRQ caméra, USB et DMA décrites plus bas.
- **sysmem.c** fournit _sbrk pour le tas. **syscalls.c** adapte la bibliothèque C au microcontrôleur. initialise_monitor_handles prépare les entrées/sorties, _read et _write sont les points de redirection. _open, _close, _fstat, _stat, _isatty, _lseek, _link, _unlink, _times, _wait, _getpid, _kill, _fork, _execve et _exit sont des adaptations minimales ou des opérations non disponibles sur cette cible.

## Application

### Démarrage et orchestration

Core/Startup/startup_stm32n657i0hxq.s et system_stm32n6xx_s.c assurent le démarrage C, SystemInit et SystemCoreClockUpdate. Le linker STM32N657I0HXQ_LRUN.ld réserve 255 Kio de code à 0x34000400, 512 Kio de données à 0x34100000 et 1 344 Kio de vidéo à 0x34200000. Les autres .ld sont des variantes CubeMX pour les configurations XSPI. Les scripts actifs se vérifient dans .cproject.

[main.c](Appli/Core/Src/main.c) appelle HAL_Init puis MX_GPIO_Init, MX_HPDMA1_Init, MX_CACHEAXI_Init, MX_I2C3_Init, MX_DCMIPP_Init, MX_USB1_OTG_HS_PCD_Init et MX_USBX_Init. Il allume le vert, appelle Camera_AppStart une fois puis exécute Camera_AppTask en boucle. Error_Handler coupe les interruptions et laisse la LED rouge fixe. assert_failed est facultatif. secure_nsc.c expose SECURE_RegisterCallback via Secure_nsclib/secure_nsc.h pour les rappels de sécurité. Le chemin actuel ne lance pas d’application non sécurisée.

[camera_config.h](Appli/Core/Inc/camera_config.h) choisit le capteur, les dimensions, le gain ISP, le rendu et la compilation de la branche USB. CAMERA_ENABLE_USB désactive la branche applicative, mais les appels MX_USB du main généré existent toujours. Les principaux types et compteurs figurent dans camera_app.h.

| Fonction de camera_app.c | Rôle |
|---|---|
| Camera_AppStart | Vérifie les pas de ligne et les formats, désactive le cache D du CPU, active le cache I, prépare les files d’images, le DMA, le modèle, le capteur et la connexion USB. |
| start_sensor | Initialise le capteur, complète le DCMIPP, arme la capture puis lance le capteur. Un NACK à la première lecture permet une nouvelle tentative après une seconde. |
| Camera_AppTask | Sert USBX, traite les transferts finis, récupère le dernier RGB, pilote YOLO et le rendu, puis publie les cadences chaque seconde. |
| schedule_display | Réserve une image YUY2 si le PC demande une vidéo. |
| finish_frame | Libère le résultat d’inférence et revient à AI_APP_WAIT_CAPTURE. |
| status_led | Vert clignotant à 1 Hz en attente, vert fixe après une trame USB terminée. Une absence de progression de plus de 2,5 s pendant le streaming déclenche une erreur. |
| Camera_TimingRecord et timing_publish | Accumulent les cycles DWT, publient les moyennes et maxima en microsecondes puis remettent à zéro les compteurs de période. |

### Capteur et image

- **gpio.c**, **hpdma.c**, **cacheaxi.c**, **i2c.c**, **dcmipp.c** et **usb_otg.c** fournissent les fonctions MX du main. Les couples HAL_CACHEAXI_MspInit/DeInit, HAL_I2C_MspInit/DeInit, HAL_DCMIPP_MspInit/DeInit et HAL_PCD_MspInit/DeInit gèrent les ressources matérielles. csi.c et csi.h sont les fichiers générés du CSI. Le réglage des deux voies, du canal virtuel, des formats et des pas de ligne est réalisé dans MX_DCMIPP_Init.
- [imx219_i2c.c](Appli/Core/Src/imx219_i2c.c) utilise write_reg et read_reg pour le bus I2C3. IMX219_I2C_Prepare pilote PF15, vérifie 0x0219 et passe brièvement en streaming puis en veille pour obtenir LP-11 avant le CSI. IMX219_I2C_Init applique la table 1640 × 1232, RAW8, binning 2 × 2. IMX219_I2C_Start active 0x0100 et relit le mode, HTS et VTS. L’exposition et les gains du capteur sont dans la table.
- **ov5647_i2c.c** conserve le capteur alternatif. camera_bus_init prépare le bus, sensor_write et sensor_read_diag accèdent aux registres, sensor_table déroule une liste. OV5647_I2C_Init vérifie l’identité puis applique le profil VGA RAW10. OV5647_I2C_Start lance le flux. Le changement de capteur impose aussi d’adapter CubeMX.

| Module | Fonctions et responsabilités |
|---|---|
| [camera_dcmipp.c](Appli/Core/Src/camera_dcmipp.c) | resize_config calcule les rapports de réduction. Camera_DCMIPP_Init partage le flux, applique le gain ×4, le dématriçage RGGB, la correction gamma et la matrice YUV BT.601. PIPE2 découpe le carré central de 1232 × 1232 puis le réduit à 256 × 256. PIPE1 réduit l’image complète à 320 × 240. |
| camera_dcmipp.c | Camera_DCMIPP_StartRGB lance PIPE2 en double tampon continu. Camera_DCMIPP_SnapshotUSB arme PIPE1 pour une seule image. Camera_DCMIPP_Stop arrête les pipes en cas de panne. Camera_DCMIPP_TraceIRQ compte les interruptions. |
| camera_dcmipp.c | HAL_DCMIPP_PIPE_FrameEventCallback signale la fin d’écriture. HAL_DCMIPP_CSI_EndOfFrameEventCallback déclenche la préparation de la prochaine capture vidéo. HAL_DCMIPP_PIPE_ErrorCallback et HAL_DCMIPP_ErrorCallback mémorisent la panne. |
| [camera_csi.c](Appli/Core/Src/camera_csi.c) | Camera_CSI_Init prépare le remplissage si nécessaire. Camera_CSI_Start active les événements de trame et arme les deux tampons RGB. Camera_CSI_TraceIRQ compte les débuts SOF et fins EOF de chaque canal virtuel, et relève les erreurs. |
| camera_csi.c | Camera_CSI_FrameReady publie la dernière capture et son numéro SOF. Camera_CSI_AcquireFrame choisit le tampon terminé et écarte les données trop anciennes. Camera_CSI_RequestDisplay réserve la prochaine sortie PIPE1. Camera_CSI_Blanking l’arme entre deux trames, une fois sur deux à 60 Hz. Camera_CSI_TakeDisplay récupère l’identifiant associé. |
| camera_csi.c | Camera_CSI_CaptureError mémorise une erreur. Camera_CSI_Task surveille le délai d’une seconde sans capture puis arrête proprement les pipes. Camera_CSI_Failed expose l’état. |
| [camera_dma.c](Appli/Core/Src/camera_dma.c) | Camera_DMA_Init vérifie les 256 répétitions et inscrit les rappels. Camera_DMA_Copy recharge le compteur et lance 256 lignes de 768 octets via HPDMA12 vers l’entrée du réseau. complete mesure la durée et rejette une copie devenue obsolète. failure conserve l’erreur HAL. Camera_DMA_Status expose l’avancement. |

Les deux images RGB occupent 393 216 octets et les deux images YUY2 409 600 octets. Total des quatre tampons vidéo, **802 816 octets (784 Kio)**. L’entrée du NPU, ses activations, ses poids et les paquets USBX sont des allocations distinctes. Les marges de 40 lignes en haut et en bas sont initialisées en gris. La zone couverte par YOLO se projette horizontalement de x = 40 à 279 dans la webcam. Les deux bandes latérales de l’image active restent visibles mais ne sont pas analysées.

### Inférence et décodage

- [camera_yolo.c](Appli/Core/Src/camera_yolo.c) orchestre les états. Camera_YOLO_Init initialise le modèle et récupère son entrée. Camera_YOLO_Begin lance la copie ou termine immédiatement en prévisualisation. Camera_YOLO_Task passe de COPYING à BEGIN_INFERENCE puis INFERENCE et DONE. Une copie dépassée devient DROPPED. Camera_YOLO_Dropped, Camera_YOLO_Done et Camera_YOLO_Failed interrogent ces états. Camera_YOLO_Input et Camera_YOLO_Result retournent les pointeurs. Camera_YOLO_Release remet la machine au repos.
- [camera_model_st.c](Appli/Core/Src/camera_model_st.c) adapte le réseau ST. Camera_Model_ST_Init vérifie la taille du modèle, copie le pool avec le canal 13, recalcule la somme puis initialise LL_ATON. Camera_Model_ST_Input retourne le tampon attendu. Camera_Model_ST_Begin vérifie son adresse et lance le chronométrage. Camera_Model_ST_Poll avance le moteur par bloc d’exécution, surveille le délai d’une seconde, décode la sortie et réarme le réseau. camera_model_st.h définit CameraAIStatus, CameraDetection et CameraAIResult.
- **X-CUBE-AI/App/network.c et network.h** décrivent le réseau compilé. LL_ATON_EC_Network_Init_Default et LL_ATON_EC_Inference_Init_Default préparent le réseau et une inférence. LL_ATON_EpochBlockItems_Default fournit la séquence. Les fonctions LL_ATON_Start_EpochBlock_N et LL_ATON_End_EpochBlock_N pilotent les blocs générés. Les familles LL_ATON_Set_User_… et LL_ATON_Get_User_… exposent les interfaces des tampons utilisateur. Les fonctions LL_ATON_Input_Buffers_Info_Default, LL_ATON_Output_Buffers_Info_Default et LL_ATON_Internal_Buffers_Info_Default décrivent les tenseurs. Le rapport network_generate_report.txt documente la génération. LICENSE_X-CUBE-AI.txt accompagne le composant.
- [camera_decode.c](Appli/Core/Src/camera_decode.c) transforme la sortie en rectangles. Camera_DecodePersons parcourt 16 × 16 cases et cinq ancres par case. sigmoid convertit les scores et décalages. La détection mono-classe retient les scores strictement supérieurs à 0,5, trie les candidats puis utilise overlaps pour éliminer les doublons dont l’IoU dépasse 0,5. Maximum 32 résultats dans yolo_result. Les coordonnées sont déjà exprimées dans l’image USB de 320 × 320.

### Rendu et USB

- [camera_gpu.c](Appli/Core/Src/camera_gpu.c) gère les deux images YUY2. Camera_GPU_Init les préremplit. Camera_GPU_ReserveCapture et Camera_GPU_CancelCapture réservent ou rendent un tampon. Camera_GPU_Begin associe une copie des boîtes et le numéro de trame. Camera_GPU_Task effectue le dessin puis publie READY. Camera_GPU_Busy signale un rendu en cours. Camera_GPU_AcquireUSB transfère le tampon à USB. Camera_GPU_ReleaseUSB le rend libre après le dernier paquet. Camera_GPU_DiscardReady évite l’envoi d’anciennes images. Camera_GPU2D_BackendInit, Camera_GPU2D_BackendBegin et Camera_GPU2D_BackendPoll sont des points d’extension faibles qui retournent une erreur par défaut.
- **camera_image.c** exécute le rendu sur le Cortex-M55. Camera_ImageDrawBoxes limite les cadres à la zone active et trace un bord rouge de deux pixels. red_pair écrit une paire YUY2 dont les deux pixels partagent les composantes de couleur.
- [camera_usb.c](Appli/Core/Src/camera_usb.c) adapte le flux UVC. Camera_USB_PreparePHY complète le réglage de la référence à 24 MHz. Camera_USB_FixDescriptors corrige la taille en octets et le codage des trois transactions HS de 1 024 octets. Camera_USB_Start règle les FIFO puis connecte le périphérique. Camera_USB_TraceSetup et Camera_USB_TraceReply enregistrent les échanges de contrôle EP0.
- **camera_usb.c** utilise fps et payload_size selon la vitesse négociée. control_default remplit les paramètres Probe et Commit. WebcamUVC_Activate et WebcamUVC_Deactivate suivent la connexion. WebcamUVC_StreamChange traite l’ouverture et la fermeture du flux. WebcamUVC_StreamRequest traite les commandes UVC. WebcamUVC_StreamGetMaxPayloadBufferSize indique la capacité maximale. first_word prélève les quatre premiers octets pour le diagnostic.
- Camera_USB_CanSubmit vérifie disponibilité et cadence. Camera_USB_Busy indique la propriété du tampon. Camera_USB_Submit prépare la trame et alterne le bit FID. Camera_USB_Task copie les fragments avec deux octets d’en-tête et marque le dernier EOF. WebcamUVC_StreamPayloadDone compte les transferts terminés et libère la trame à la fin effective. Le profil annonce 30 i/s en High Speed et 1 i/s en Full Speed. La cadence réelle se lit dans webcam_diag.usb_fps.
- **stm32n6xx_it.c** relaie CSI_IRQHandler et DCMIPP_IRQHandler aux fonctions de trace puis à la HAL. HPDMA1_Channel12_IRQHandler déclenche les rappels de copie. USB1_OTG_HS_IRQHandler encadre HAL_PCD_IRQHandler par les traces EP0.

### USBX généré

| Fichier sous Appli/USBX | Rôle |
|---|---|
| App/app_usbx.c et .h | MX_USBX_Init initialise la mémoire, transmet l’état à webcam_usbx_init_status et lance la partie périphérique. _ux_utility_interrupt_disable, _ux_utility_interrupt_restore et _ux_utility_time_get adaptent les primitives au fonctionnement sans RTOS. |
| App/app_usbx_device.c et .h | MX_USBX_Device_Init appelle MX_USBX_Device_Stack_Init pour créer les frameworks, enregistrer la classe vidéo et relier le contrôleur STM32. MX_USBX_Device_Stack_DeInit libère la pile. USBD_ChangeFunction reçoit les changements d’état. |
| App/ux_device_video.c et .h | Les six fonctions USBD_VIDEO_Activate, Deactivate, StreamChange, StreamPayloadDone, StreamRequest et StreamGetMaxPayloadBufferSize transmettent les événements aux homologues WebcamUVC de camera_usb.c. |
| App/ux_device_descriptors.c et .h | USBD_Get_Device_Framework_Speed, USBD_Get_String_Framework et USBD_Get_Language_Id_Framework fournissent les descripteurs. USBD_Get_Interface_Number et USBD_Get_Configuration_Number retrouvent les indices. USBD_Desc_GetString et USBD_Desc_GetLen convertissent les chaînes. |
| Même module | USBD_Device_Framework_Builder construit le jeu de descripteurs. USBD_FrameWork_AddClass, AddToConfDesc, FindFreeIFNbr, AddConfDesc, AssignEp et VIDEO_Desc ajoutent classes, interfaces, endpoints et format vidéo. |
| App/ux_user.h et Target/ux_stm32_config.h | Paramètres USBX et adaptation STM32. Le code retient 65 536 octets pour USBX_MEMORY_STACK_SIZE et 131 072 pour USBX_APP_MEM_POOL_SIZE. |

## Diagnostic rapide

| Observation | Où regarder |
|---|---|
| Démarrage interrompu | boot_stage, boot_error, flash_init_status et boot_dma_error. boot_error 1 concerne l’en-tête, 2 la somme, 3 les vecteurs, 4 l’adresse mappée et 5 le DMA. |
| Le modèle ne démarre pas | model_dma_bytes, model_dma_error, yolo_diag.model_status et la somme header[4]. |
| Caméra absente | webcam_diag.sensor_id, i2c_error, failed_register, camera_diag.sensor_stream, sensor_hts et sensor_vts. |
| Capture ou IA lente | webcam_diag.csi_fps, capture_fps, yolo_fps, dma_us et rgb_dropped. Vérifier également yolo_diag.inference_ms. |
| Écran gris ou USB lent | usb_enum_diag, webcam_diag.usb_active, streaming, frames_queued, frames_completed, last_frame_bytes, usb_fps, short_transfers et payload_underflows. Une trame complète contient 204 800 octets de pixels. |
| Détections | yolo_result.count puis yolo_result.boxes[i]. Les champs sont x, y, width, height, score et class_id. |

L’External Loader est indépendant de cette boucle. La copie du dépôt conserve le retour SPI après Octal DDR, les vérifications JEDEC et la gestion bornée des secteurs. Le diagnostic d’écriture sur secteur de test et le benchmark restent uniquement dans le projet de développement du Bureau.
