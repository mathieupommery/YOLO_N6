#include "ov5647_i2c.h"
#include "camera_app.h"
extern I2C_HandleTypeDef hi2c3;
struct sensor_reg { uint16_t address; uint8_t value; };
// SPDX-License-Identifier: GPL-2.0-only
// Register tables from raspberrypi/linux rpi-6.12.y drivers/media/i2c/ov5647.c.
// Original driver: Sylwester Nawrocki, Jonathan Corbet, Synopsys, Inc.
/* OV5647 : mise sous tension, configuration commune, profil VGA, puis
 * démarrage après armement du CSI. Les sorties sont mises au repos
 * avant le reset logiciel. Voir la fiche OV5647, chapitres 4 et 7.
 */
static const struct sensor_reg ov5647_power_on[] = {
	{0x3000, 0x0f}, /* PAD OEN0 : commande des sorties parallèles Y[11:8]. */
	{0x3001, 0xff}, /* PAD OEN1 : commande des sorties parallèles Y[7:0]. */
	{0x3002, 0xe4}, /* PAD OEN2 : sorties de synchronisation, PCLK et GPIO. */
	{0x4800, 0x25}, /* Phase de repos MIPI, voie d’horloge désactivée. */
	{0x4202, 0x0f}, /* Blocage temporaire des trames avant configuration. */
	{0x300d, 0x01}, /* Mise en attente des sorties pendant la configuration. */
};

static const struct sensor_reg ov5647_common_regs[] = {
	{0x0100, 0x00}, /* Veille logicielle pendant la configuration. */
	{0x0103, 0x01}, /* Reset logiciel, suivi de 10 ms d'attente dans sensor_table(). */
	{0x3034, 0x1a}, /* PLL et profondeur MIPI du profil RAW10. */
	{0x303c, 0x11}, /* PLL secondaire, pompe de charge et division système. */
	{0x3106, 0xf5}, /* Arbre d'horloge interne, conserver avec le profil PLL. */
	{0x3827, 0xec}, /* Temporisation interne non détaillée dans la fiche publique. */
	{0x370c, 0x03}, /* Séquence de lecture interne, valeur de référence du pilote. */
	{0x5000, 0x06}, /* ISP : correction des pixels défectueux noirs et blancs active, correction optique désactivée. */
	{0x5003, 0x08}, /* ISP : tampon actif (bit 3), sélection automatique du binning ISP désactivée. */
	{0x5a00, 0x08}, /* Paramètre interne non détaillé, conserver la valeur du pilote. */
	{0x3000, 0x00}, /* PAD OEN0 : commande des sorties parallèles Y[11:8]. */
	{0x3001, 0x00}, /* PAD OEN1 : commande des sorties parallèles Y[7:0]. */
	{0x3002, 0x00}, /* PAD OEN2 : sorties de synchronisation, PCLK et GPIO. */
	{0x3016, 0x08}, /* PHY MIPI : activation des pads (bit 3). */
	{0x3017, 0xe0}, /* PHY MIPI : polarisation des sorties haute vitesse. */
	{0x3018, 0x44}, /* Contrôle des voies et de la couche physique MIPI, profil CSI-2 à deux voies. */
	{0x301c, 0xf8}, /* Réglage système du pilote, détail des bits non confirmé. */
	{0x301d, 0xf0}, /* Réglage système du pilote, détail des bits non confirmé. */
	{0x3a18, 0x00}, /* Plafond du gain automatique AGC, bits hauts. Sans effet sur le gain manuel. */
	{0x3a19, 0xf8}, /* Plafond AGC, octet bas : 0x00F8, soit 15,5x en unités de 1/16. */
	{0x3c01, 0x80}, /* Bit 7 : sélection manuelle de la fréquence anti-scintillement (50/60 Hz). */
	{0x3b07, 0x0c}, /* Synchronisation flash / exposition externe FREX, inversion FREX active. */
	{0x3630, 0x2e}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3632, 0xe2}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3633, 0x23}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3634, 0x44}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3636, 0x06}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3620, 0x64}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3621, 0xe0}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3600, 0x37}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3704, 0xa0}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3703, 0x5a}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3715, 0x78}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3717, 0x01}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3731, 0x02}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x370b, 0x60}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3705, 0x1a}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3f05, 0x02}, /* Réglage interne 0x3Fxx, fonction précise non confirmée. */
	{0x3f06, 0x10}, /* Réglage interne 0x3Fxx, fonction précise non confirmée. */
	{0x3f01, 0x0a}, /* Réglage interne 0x3Fxx, fonction précise non confirmée. */
	{0x3a0f, 0x58}, /* AEC : seuil haut d'entrée dans la zone stable (88). */
	{0x3a10, 0x50}, /* AEC : seuil bas d'entrée dans la zone stable (80). */
	{0x3a1b, 0x58}, /* AEC : seuil haut de sortie de la zone stable (88). */
	{0x3a1e, 0x50}, /* AEC : seuil bas de sortie de la zone stable (80). */
	{0x3a11, 0x60}, /* AEC : seuil haut de correction rapide (96). */
	{0x3a1f, 0x28}, /* AEC : seuil bas de correction rapide (40). */
	{0x4001, 0x02}, /* Première ligne de référence pour la correction du noir (BLC). */
	{0x4000, 0x09}, /* Correction du noir active (bit 0), mode ADC 11 bits (bit 3). */
};

/* Base VGA RAW10 commune aux profils 60 et 90 i/s, deux voies CSI-2, XCLK 25 MHz. */
static const struct sensor_reg ov5647_640x480_10bpp[] = {
	{0x3035, 0x21}, /* Diviseurs PLL finaux pour XCLK 25 MHz. */
	{0x3036, 0x6f}, /* Multiplicateur PLL final 111 (0x6F). */
	{0x3037, 0x03}, /* Prédivision PLL du profil final, conserver avec 0x3035 et 0x3036. */

	{0x3821, 0x01}, /* Binning horizontal actif. Bits 2/1 : miroir ISP/capteur, ici désactivé. */
	{0x3820, 0x41}, /* Binning vertical actif. Bits 2/1 : retournement ISP/capteur, ici désactivé. */
	{0x3612, 0x59}, /* Réglage analogique interne du pilote, bits non documentés. */
	{0x3618, 0x00}, /* Réglage analogique interne du pilote, bits non documentés. */

	{0x3814, 0x35}, /* Incréments X impairs/pairs 3 et 5, sous-échantillonnage VGA. */
	{0x3815, 0x35}, /* Incréments Y impairs/pairs 3 et 5, sous-échantillonnage VGA. */

	{0x3708, 0x64}, /* Séquence de lecture interne du pilote, bits non documentés. */
	{0x3709, 0x52}, /* Séquence de lecture interne du pilote, bits non documentés. */

	{0x3800, 0x00}, /* Début X, octet haut. */
	{0x3801, 0x10}, /* Début X, octet bas : 0x0010 = 16. */
	{0x3802, 0x00}, /* Début Y, octet haut. */
	{0x3803, 0x00}, /* Début Y, octet bas : 0. */
	{0x3804, 0x0a}, /* Fin X, octet haut. */
	{0x3805, 0x2f}, /* Fin X, octet bas : 0x0A2F = 2607 inclus. */
	{0x3806, 0x07}, /* Fin Y, octet haut. */
	{0x3807, 0x9f}, /* Fin Y, octet bas : 0x079F = 1951 inclus. */

	{0x3808, 0x02}, /* Largeur CSI, octet haut. */
	{0x3809, 0x80}, /* Largeur CSI, octet bas : 0x0280 = 640 pixels. */

	{0x380a, 0x01}, /* Hauteur CSI, octet haut. */
	{0x380b, 0xe0}, /* Hauteur CSI, octet bas : 0x01E0 = 480 lignes. */

	{0x380c, 0x07}, /* HTS, octet haut : durée de ligne en périodes pixel. */
	{0x380d, 0x00}, /* HTS final 0x0700 = 1792 périodes pixel. */
	{0x3a08, 0x01}, /* Pas anti-scintillement 50 Hz, octet haut. Complété par 0x3A09. */
	{0x3a09, 0x2e}, /* Pas 50 Hz, octet bas (0x012E). Hérité du profil de base. */
	{0x3a0a, 0x00}, /* Pas anti-scintillement 60 Hz, octet haut. */
	{0x3a0b, 0xfb}, /* Pas 60 Hz, octet bas (0x00FB). Recalculer les pas si passage en automatique. */
	{0x3a0d, 0x02}, /* Nombre maximal de pas à 60 Hz en exposition automatique. */
	{0x3a0e, 0x01}, /* Nombre maximal de pas à 50 Hz en exposition automatique. */

	{0x4004, 0x02}, /* BLC : deux lignes de référence pour estimer le niveau noir. */

	{0x4814, 0x00} /* Canal virtuel MIPI VC0, identique au filtre CSI du STM32. */
};

/* Même PLL et même HTS pour les deux modes. Seul le temps mort vertical
 * change la cadence. Appliquer un seul profil avant de lancer le flux. */
#if CAMERA_SENSOR_FPS == 60U
static const struct sensor_reg ov5647_vga_60fps[] = {
	/* 92,5 MHz / (1792 x 860) = 60,02 i/s. Une ligne dure 19,373 µs. */
	{0x380e, 0x03}, /* VTS haut. */
	{0x380f, 0x5c}, /* VTS bas : 0x035C = 860 lignes. */

	/* RÉGLAGE MANUEL 60 i/s. Exposition codée en lignes << 4.
	 * 516 lignes : 00 20 40 (~10 ms, essai sous éclairage 100 Hz).
	 * 856 lignes : 00 35 80 (~16,58 ms, limite VTS - 4).
	 * Gain codé en seizièmes : 0x40 = 4x, 0x60 = 6x, 0x80 = 8x. */
	{0x3503, 0x03}, /* Exposition et gain manuels. */
	{0x3500, 0x00}, /* Exposition [19:16]. */
	{0x3501, 0x35}, /* Exposition [15:8]. */
	{0x3502, 0x80}, /* Exposition [7:0]. */
	{0x350a, 0x00}, /* Gain [9:8]. */
	{0x350b, 0x80}, /* Gain [7:0], 8x. */
};
#define OV5647_PROFILE ov5647_vga_60fps
#else
static const struct sensor_reg ov5647_vga_90fps[] = {
	{0x380e, 0x02}, /* VTS, octet haut : nombre total de lignes par trame. */
	{0x380f, 0x3d}, /* VTS final 0x023D = 573 lignes. */

	/* RÉGLAGE MANUEL DE LA LUMINOSITÉ — modifier les valeurs ci-dessous.
	 * Avec 0x3503 = 0x03, les seuils AEC et le plafond AGC ne pilotent
	 * pas la luminosité. Modifier un seul paramètre à la fois.
	 *
	 * Profil nominal : 92,5 MHz / (1792 x 573) = 90,08 images/s.
	 * Durée de ligne = HTS / horloge pixel = 19,373 µs.
	 * Exposition : arrondir la durée en µs / 19,373, puis décaler de 4 bits.
	 * Lignes   Durée       0x3500  0x3501  0x3502
	 *   258     5,00 ms     0x00    0x10    0x20   moins de flou
	 *   465     9,01 ms     0x00    0x1D    0x10   ancien réglage
	 *   516    10,00 ms     0x00    0x20    0x40   essai sous éclairage 100 Hz
	 *   569    11,02 ms     0x00    0x23    0x90   réglage actuel, limite VTS - 4
	 * Au-delà, risque de rallonger la trame. Recalculer si HTS/PLL/VTS changent.
	 *
	 * Gain = ((0x350A & 3) << 8 | 0x350B) / 16, avec les contenus des registres.
	 * Pour 0x350A = 0, choisir 0x350B : 0x10 = 1x, 0x20 = 2x, 0x40 = 4x,
	 * 0x60 = 6x, 0x80 = 8x. Plus de gain amplifie aussi le bruit.
	 */
	{0x3503, 0x03}, /* 0x03 : gain et exposition manuels. Bit 2 à zéro, VTS automatique autorisé. */
	{0x3500, 0x00}, /* Exposition [19:16], seuls les 4 bits bas sont utilisés. */
	{0x3501, 0x23}, /* Exposition [15:8]. */
	{0x3502, 0x90}, /* Exposition [7:0], les 4 bits bas restent à zéro pour des lignes entières. */
	{0x350a, 0x00}, /* Gain [9:8], seuls les deux bits bas sont utilisés. */
	{0x350b, 0x80}, /* Gain [7:0], 0x80 donne 8x avec 0x350A à zéro. */
};
#define OV5647_PROFILE ov5647_vga_90fps
#endif

/* Libérer le flux uniquement lorsque le récepteur est prêt. */
static const struct sensor_reg ov5647_stream_on[] = {
	{0x0100, 0x01}, /* Sortie de veille. */
	{0x4800, 0x04}, /* Horloge MIPI continue. */
	{0x4202, 0x00}, /* Autoriser les trames. */
	{0x300d, 0x00}, /* Activer les sorties. */
};

#define REG_COUNT(table) (sizeof(table) / sizeof((table)[0]))

static int sensor_write(uint16_t address, uint8_t value) {
	if (HAL_I2C_Mem_Write(&hi2c3, 0x36U << 1, address,
	I2C_MEMADD_SIZE_16BIT, &value, 1, 100) != HAL_OK) {
		webcam_diag.failed_register = address;
		webcam_diag.i2c_error = HAL_I2C_GetError(&hi2c3);
		return -1;
	}
	return 0;
}
static uint32_t sensor_read_diag(uint16_t address) {
	uint8_t value = 0;
	if (HAL_I2C_Mem_Read(&hi2c3, 0x36U << 1, address, I2C_MEMADD_SIZE_16BIT,
			&value, 1, 100) != HAL_OK) {
		camera_diag.sensor_read_errors++;
		return 0xffffffffU;
	}
	return value;
}
static int sensor_table(const struct sensor_reg *r, size_t count) {
	for (size_t i = 0; i < count; i++) {
		if (sensor_write(r[i].address, r[i].value))
			return -1;
		if (r[i].address == 0x0103)
			HAL_Delay(10);
	}
	return 0;
}
static int camera_bus_init(void) {
	/* GPIO and I2C3 are initialised once by CubeMX in main.c. */
	HAL_GPIO_WritePin(GPIOF, GPIO_PIN_15, GPIO_PIN_RESET);
	HAL_Delay(5);
	HAL_GPIO_WritePin(GPIOF, GPIO_PIN_15, GPIO_PIN_SET);
	HAL_Delay(25);
	return HAL_I2C_GetState(&hi2c3) == HAL_I2C_STATE_READY ? 0 : -1;
}

/* Adresse I2C 7 bits 0x36, décalée de 1 pour la HAL. Registres sur 16 bits. */
int OV5647_I2C_Init(void)
{
	uint8_t id[2] = { 0 };
	webcam_diag.stage = 2;
	if (camera_bus_init()) {
		webcam_diag.error = 1;
		return -1;
	}
	/* Identifiant : 0x300A = 0x56, puis 0x300B = 0x47. */
	if (HAL_I2C_Mem_Read(&hi2c3, 0x36U << 1, 0x300a, I2C_MEMADD_SIZE_16BIT, id,
			2, 100) != HAL_OK) {
		webcam_diag.error = 2;
		webcam_diag.i2c_error = HAL_I2C_GetError(&hi2c3);
		return -1;
	}
	webcam_diag.sensor_id = ((uint32_t) id[0] << 8) | id[1];
	if (webcam_diag.sensor_id != 0x5647) {
		webcam_diag.error = 3;
		return -1;
	}
	webcam_diag.stage = 3;
	if (sensor_table(ov5647_power_on, REG_COUNT(ov5647_power_on))) {
		webcam_diag.error = 4;
		return -1;
	}
	HAL_Delay(5);
	if (sensor_table(ov5647_common_regs, REG_COUNT(ov5647_common_regs)) ||
	    sensor_table(ov5647_640x480_10bpp, REG_COUNT(ov5647_640x480_10bpp)) ||
	    sensor_table(OV5647_PROFILE, REG_COUNT(OV5647_PROFILE))) {
		webcam_diag.error = 4;
		return -1;
	}
	return 0;
}

int OV5647_I2C_Start(void)
{
	if (sensor_table(ov5647_stream_on, REG_COUNT(ov5647_stream_on))) {
		webcam_diag.error = 6;
		return -1;
	}
	/* Relecture seule : sorties, flux, PLL et durées effectives HTS/VTS. */
	camera_diag.sensor_oe0 = sensor_read_diag(0x3000);
	camera_diag.sensor_oe1 = sensor_read_diag(0x3001);
	camera_diag.sensor_oe2 = sensor_read_diag(0x3002);
	camera_diag.sensor_stream = sensor_read_diag(0x0100);
	camera_diag.sensor_mipi = sensor_read_diag(0x4800);
	camera_diag.sensor_pad = sensor_read_diag(0x300d);
	camera_diag.sensor_frame_off = sensor_read_diag(0x4202);
	camera_diag.sensor_pll35 = sensor_read_diag(0x3035);
	camera_diag.sensor_pll36 = sensor_read_diag(0x3036);
	camera_diag.sensor_pll37 = sensor_read_diag(0x3037);
	camera_diag.sensor_hts = (sensor_read_diag(0x380c) << 8)
			| sensor_read_diag(0x380d);
	camera_diag.sensor_vts = (sensor_read_diag(0x380e) << 8)
			| sensor_read_diag(0x380f);
	/* Consignes relues sur le capteur. Vérifier sensor_read_errors avant usage. */
	camera_diag.sensor_manual = sensor_read_diag(0x3503);
	camera_diag.sensor_exposure_lines = ((sensor_read_diag(0x3500) & 0x0fU) << 12)
			| (sensor_read_diag(0x3501) << 4)
			| (sensor_read_diag(0x3502) >> 4);
	camera_diag.sensor_gain_x16 = ((sensor_read_diag(0x350a) & 3U) << 8)
			| sensor_read_diag(0x350b);
	return 0;
}
