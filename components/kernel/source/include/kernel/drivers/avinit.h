#ifndef _AVDRIVER_AVINIT_H
#define _AVDRIVER_AVINIT_H

int llav_dis_init(void);
int llav_hdmi_init(void);
int h1700_llav_dis_init(void);
int h1700_llav_hdmi_init(void);
int hdmi_rx_dev_init(void);
int llav_vdec_init(void);
int llav_ksc_init(void);

int viddec_driver_init(void);
int viddec_driver_exit(void);
int auddec_driver_init(void);
int auddec_driver_exit(void);

int i2si_tx_driver_init(void);
int i2si_tx_driver_exit(void);

int i2si_txb_driver_init(void);

int i2si_txb_driver_exit(void);

int i2sitxb_platform_init(void);
int audsink_driver_init(void);
int apll_dai_init(void);

int depll_dai_init(void);
int i2so_platform_init(void);
int i2si_platform_init(void);
int i2sitx_platform_init(void);

int i2si0_platform_init(void);


int pcmi_platform_init(void);
int pcmi0_platform_init(void);


int hc_dai_link_init(void);

int i2s_dai_init(void);
int i2si0_dai_init(void);

#if CONFIG_AUDIO_I2SI1_SUPPORT
int i2si1_dai_init(void);
int i2si1_platform_init(void);
#endif

#if CONFIG_AUDIO_I2SI2_SUPPORT
int i2si2_platform_init(void);
int i2si2_dai_init(void);
#endif

int pcmi0_dai_init(void);

#if CONFIG_AUDIO_PCMI1_SUPPORT
int pcmi1_dai_init(void);
int pcmi1_platform_init(void);
#endif

#if CONFIG_AUDIO_PCMI2_SUPPORT
int pcmi2_dai_init(void);
int pcmi2_platform_init(void);
#endif

int cs4344_dai_init(void);
int pwm_dai_init(void);
int cjc8990_dai_init(void);
int cjc8988_dai_init(void);
int cl3016_dai_init(void);
int jy6311_dai_init(void);
int acm8623_dai_init(void);
int es9018_dai_init(void);
int es7243i_dai_init(void);
int tdmi_platform_init(void);
int tdmi_dai_init(void);
int pdmi0_platform_init(void);
int pdmi0_dai_init(void);
int spin_platform_init(void);
int spo_dai_init(void);
int i2so_spo_dai_init(void);
int spo_platform_init(void);
int i2so_spo_platform_init(void);
int pcmo_dai_init(void);
int pcmo_platform_init(void);
int htx_dai_init(void);
int htx_platform_init(void);
int hdmi_audio_dai_init(void);
int wm8960_dai_init(void);
int wm8960i_dai_init(void);
int wm8960_for_i2si_dai_init(void);

int cjc8988b_dai_init(void);
int cjc8990b_dai_init(void);
int reset_cjc8990_a(void);
int reset_cjc8990_b(void);
int reset_cjc8988_a(void);
int reset_cjc8988_b(void);

int sc2601_dai_init(void);
int reset_sc2601(void);


int jy6311b_dai_init(void);
int reset_jy6311_a(void);
int reset_jy6311_b(void);


int wm8960b_dai_init(void);
int wm8960ib_dai_init(void);
int cl3016b_dai_init(void);
int reset_cl3016_a(void);
int reset_cl3016_b(void);



int i2sb_dai_init(void);
int pcmob_dai_init(void);
int pcmob_platform_init(void);
int i2sib_platform_init(void);
int i2sob_platform_init(void);
int pcmib_platform_init(void);
int pcmib_dai_init(void);
int pcmi_dai_init(void);

int vidsink_init(void);
int vindvp_init(void);
int tv_decoder_init(void);
int h1512_vin_init(void);
int h1600_vin_init(void);
int h1700_vin_init(void);

int mipi_init(void);
int h1700_mipi_init(void);
int mipi_exit(void);
int pq_init(void);
int avsync_driver_init(void);

void set_config_hccast_type(int type);
int get_config_hccast_type(void);

int imgdec_driver_init(void);
int imgdec_driver_exit(void);

int h264_enc_init(void);
int jpeg_enc_dev_init(void);
int dit_dev_init(void);

enum HCCAST_TYPE{
	HCCAST_TYPE_NONE,
	HCCAST_TYPE_MIRROR,
	HCCAST_TYPE_AIR,
	HCCAST_TYPE_DLNA,
};

#endif
