#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <kernel/list.h>
#include <kernel/io.h>
#include <nuttx/fs/fs.h>
#include <kernel/drivers/snd.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <nuttx/wqueue.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/lib/fdt_api.h>

static LIST_HEAD(__dais);
static LIST_HEAD(__platforms);
static uint32_t card_bitmap = 0xffffffff;
static int ref_cnt = 0;
#define SND_CLK_DOMAIN_MAX 2
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

struct snd_soc_card {
	struct list_head platforms;
	struct list_head dais;

	int id;
};

struct snd_platform_device {
	struct snd_soc_platform *platform;
	snd_pcm_uframes_t avail_min;
	wait_queue_head_t wait;
	SemaphoreHandle_t mutex;
	int ntkey;
	bool configured;
	uint8_t clk_domain;
	uint8_t clk_family;
	uint32_t clk_rate;
};

struct snd_clk_domain_state {
	uint8_t locked;
	uint8_t family;
	uint16_t reserved;
	uint32_t lock_rate;
	uint32_t ref_cnt;
};

static struct snd_clk_domain_state clk_domains[SND_CLK_DOMAIN_MAX];
static int snd_clkb_independent = 0;
static int snd_clk_policy_inited = 0;

static void snd_clk_parse_policy(void)
{
	int np_a, np_b;
	const char *mode_a = NULL;
	const char *mode_b = NULL;
	int has_a = 0;
	int has_b = 0;

	if (snd_clk_policy_inited) {
		return;
	}

	np_a = fdt_node_probe_by_path("/hcrtos/i2s");
	if (np_a >= 0 &&
	    fdt_get_property_string_index(np_a, "clock-mode", 0, &mode_a) == 0 &&
	    mode_a != NULL) {
		has_a = 1;
	}

	np_b = fdt_node_probe_by_path("/hcrtos/i2sb");
	if (np_b >= 0 &&
	    fdt_get_property_string_index(np_b, "clock-mode", 0, &mode_b) == 0 &&
	    mode_b != NULL) {
		has_b = 1;
	}

	/* both clock-mode exist and different => snd-a/snd-b family can differ */
	if (has_a && has_b && strcmp(mode_a, mode_b) != 0) {
		snd_clkb_independent = 1;
	} else {
		snd_clkb_independent = 0;
	}

	snd_clk_policy_inited = 1;
}

static int snd_get_domain(struct snd_soc_platform *platform)
{
	const char *name = platform ? platform->devname : NULL;
	size_t len = name ? strlen(name) : 0;

	if (len > 0 && name[len - 1] == 'b') {
		return SND_CLK_DOMAIN_B;
	}
	return SND_CLK_DOMAIN_A;
}

static int snd_platform_no_clk(struct snd_soc_platform *platform)
{
	if (!platform || !platform->devname) {
		return 0;
	}
	if (!strcmp(platform->devname, "spin") ||
	    !strcmp(platform->devname, "htx")) {
		return 1;
	}
	return 0;
}

static int snd_rate_family(unsigned int rate);
static int snd_infer_rate_family(unsigned int rate);
static unsigned int snd_family_base_rate(int family);

struct snd_rate_map {
	uint32_t flag;
	unsigned int rate;
	int family;
};

static const struct snd_rate_map snd_rate_table[] = {
	{ SND_PCM_RATE_5512, 5512, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_8000, 8000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_11025, 11025, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_12000, 12000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_16000, 16000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_22050, 22050, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_24000, 24000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_32000, 32000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_44100, 44100, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_48000, 48000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_64000, 64000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_88200, 88200, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_96000, 96000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_128000, 128000, SND_CLK_FAMILY_48K },
	{ SND_PCM_RATE_176400, 176400, SND_CLK_FAMILY_44K },
	{ SND_PCM_RATE_192000, 192000, SND_CLK_FAMILY_48K },
};

static uint32_t snd_rate_to_flag(unsigned int rate)
{
	size_t i;

	for (i = 0; i < sizeof(snd_rate_table) / sizeof(snd_rate_table[0]); i++) {
		if (snd_rate_table[i].rate == rate) {
			return snd_rate_table[i].flag;
		}
	}
	return 0;
}

static unsigned int snd_pick_rate_by_cap_family(unsigned int requested_rate,
						uint32_t cap_rates,
						int preferred_family,
						int allow_any_family)
{
	size_t i;
	unsigned int best_rate = 0;
	uint32_t best_diff = 0xffffffffu;
	unsigned int best_any_rate = 0;
	uint32_t best_any_diff = 0xffffffffu;

	if (cap_rates == 0) {
		return requested_rate;
	}

	if (snd_rate_to_flag(requested_rate) & cap_rates) {
		if (preferred_family == SND_CLK_FAMILY_UNKNOWN ||
		    snd_rate_family(requested_rate) == preferred_family) {
			return requested_rate;
		}
	}

	/*
	 * For non-table rates that are an integer multiple of family base rate,
	 * prefer locking to family base rate when it is supported.
	 * Example: 705600 (16 * 44100) -> 44100.
	 */
	if (snd_rate_to_flag(requested_rate) == 0 &&
	    preferred_family != SND_CLK_FAMILY_UNKNOWN) {
		unsigned int base = snd_family_base_rate(preferred_family);
		if (base != 0 &&
		    requested_rate >= base &&
		    (requested_rate % base) == 0 &&
		    (snd_rate_to_flag(base) & cap_rates)) {
			return base;
		}
	}

	for (i = 0; i < sizeof(snd_rate_table) / sizeof(snd_rate_table[0]); i++) {
		const struct snd_rate_map *r = &snd_rate_table[i];
		uint32_t diff;
		if ((cap_rates & r->flag) == 0) {
			continue;
		}
		diff = (r->rate > requested_rate) ?
			(r->rate - requested_rate) : (requested_rate - r->rate);
		if (preferred_family != SND_CLK_FAMILY_UNKNOWN) {
			if (r->family == preferred_family && diff < best_diff) {
				best_diff = diff;
				best_rate = r->rate;
			} else if (allow_any_family && diff < best_any_diff) {
				best_any_diff = diff;
				best_any_rate = r->rate;
			}
		} else if (diff < best_any_diff) {
			best_any_diff = diff;
			best_any_rate = r->rate;
		}
	}

	if (preferred_family != SND_CLK_FAMILY_UNKNOWN) {
		return best_rate ? best_rate : (allow_any_family ? best_any_rate : 0);
	}
	return best_any_rate;
}

static int snd_rate_family(unsigned int rate)
{
	switch (rate) {
	case 5512:
	case 11025:
	case 22050:
	case 44100:
	case 88200:
	case 176400:
		return SND_CLK_FAMILY_44K;
	case 8000:
	case 12000:
	case 16000:
	case 24000:
	case 32000:
	case 48000:
	case 64000:
	case 96000:
	case 128000:
	case 192000:
		return SND_CLK_FAMILY_48K;
	default:
		return SND_CLK_FAMILY_UNKNOWN;
	}
}

static unsigned int snd_family_base_rate(int family)
{
	if (family == SND_CLK_FAMILY_44K) {
		return 44100;
	}
	if (family == SND_CLK_FAMILY_48K) {
		return 48000;
	}
	return 0;
}

static int snd_infer_rate_family(unsigned int rate)
{
	int family = snd_rate_family(rate);
	unsigned int base44k = snd_family_base_rate(SND_CLK_FAMILY_44K);
	unsigned int base48k = snd_family_base_rate(SND_CLK_FAMILY_48K);

	if (family != SND_CLK_FAMILY_UNKNOWN) {
		return family;
	}

	if (base44k != 0 && rate >= base44k && (rate % base44k) == 0) {
		return SND_CLK_FAMILY_44K;
	}
	if (base48k != 0 && rate >= base48k && (rate % base48k) == 0) {
		return SND_CLK_FAMILY_48K;
	}

	return SND_CLK_FAMILY_UNKNOWN;
}

static uint32_t snd_family_mask(int family)
{
	if (family == SND_CLK_FAMILY_44K) {
		return SND_PCM_RATE_11025 | SND_PCM_RATE_22050 |
		       SND_PCM_RATE_44100 | SND_PCM_RATE_88200 |
		       SND_PCM_RATE_176400;
	}
	if (family == SND_CLK_FAMILY_48K) {
		return SND_PCM_RATE_8000 | SND_PCM_RATE_12000 |
		       SND_PCM_RATE_16000 | SND_PCM_RATE_24000 |
		       SND_PCM_RATE_32000 | SND_PCM_RATE_48000 |
		       SND_PCM_RATE_64000 | SND_PCM_RATE_96000 |
		       SND_PCM_RATE_128000 | SND_PCM_RATE_192000;
	}
	return 0;
}

static unsigned int snd_clk_pick_available_rate(int domain,
						 unsigned int requested_rate,
						 uint32_t cap_rates,
						 int *out_family)
{
	int other = domain ^ 1;
	int req_family = snd_infer_rate_family(requested_rate);
	int target_family = req_family;
	unsigned int target_rate = requested_rate;

	taskENTER_CRITICAL();

	if (clk_domains[domain].locked) {
		target_family = clk_domains[domain].family;
		target_rate = clk_domains[domain].lock_rate;
	} else if (!snd_clkb_independent &&
		   (clk_domains[other].locked || clk_domains[other].ref_cnt > 0)) {
		target_family = clk_domains[other].family;
	} else if (clk_domains[domain].ref_cnt > 0) {
		target_family = clk_domains[domain].family;
	}

	taskEXIT_CRITICAL();

	if (cap_rates) {
		if (clk_domains[domain].locked) {
			if (!(snd_rate_to_flag(target_rate) & cap_rates)) {
				return 0;
			}
		} else if (!snd_clkb_independent &&
			   (clk_domains[other].locked || clk_domains[other].ref_cnt > 0)) {
			target_rate = snd_pick_rate_by_cap_family(requested_rate,
								  cap_rates,
								  target_family,
								  0);
		} else if (clk_domains[domain].ref_cnt > 0) {
			target_rate = snd_pick_rate_by_cap_family(requested_rate,
								  cap_rates,
								  target_family,
								  0);
		} else {
			target_rate = snd_pick_rate_by_cap_family(requested_rate,
								   cap_rates,
								   req_family,
								   1);
		}
	}

	if (target_rate == 0) {
		return 0;
	}

	if (req_family == SND_CLK_FAMILY_UNKNOWN) {
		if (target_family == SND_CLK_FAMILY_UNKNOWN) {
			target_family = SND_CLK_FAMILY_48K;
		}
		target_rate = snd_pick_rate_by_cap_family(requested_rate,
							  cap_rates,
							  target_family,
							  1);
	}

	if (out_family) {
		*out_family = target_family;
	}
	return target_rate;
}

static int snd_clk_lock_domain(int domain, unsigned int rate)
{
	int family = snd_rate_family(rate);
	int other = domain ^ 1;

	if (family == SND_CLK_FAMILY_UNKNOWN || rate == 0) {
		return -EINVAL;
	}

	if (domain < 0 || domain >= SND_CLK_DOMAIN_MAX) {
		return -EINVAL;
	}

	if ((clk_domains[domain].ref_cnt > 0 &&
	     clk_domains[domain].family != family) ||
	    (!snd_clkb_independent &&
	     ((clk_domains[other].ref_cnt > 0 &&
	       clk_domains[other].family != family) ||
	      (clk_domains[other].locked &&
	       clk_domains[other].family != family)))) {
		return -EBUSY;
	}

	clk_domains[domain].locked = 1;
	clk_domains[domain].family = family;
	clk_domains[domain].lock_rate = rate;
	return 0;
}

static int snd_clk_unlock_domain(int domain)
{
	if (domain < 0 || domain >= SND_CLK_DOMAIN_MAX) {
		return -EINVAL;
	}
	if (clk_domains[domain].ref_cnt > 0) {
		return -EBUSY;
	}
	clk_domains[domain].locked = 0;
	clk_domains[domain].family = SND_CLK_FAMILY_UNKNOWN;
	clk_domains[domain].lock_rate = 0;
	return 0;
}

static int snd_clk_prepare(struct snd_soc_platform *platform,
			   struct snd_platform_device *dev,
			   struct snd_pcm_params *params,
			   uint32_t cap_rates)
{
	int domain = (params->clk_domain == SND_CLK_DOMAIN_AUTO ||
		      params->clk_domain >= SND_CLK_DOMAIN_MAX) ?
		snd_get_domain(platform) : params->clk_domain;
	int other = domain ^ 1;
	unsigned int requested_rate = params->rate;
	int target_family = SND_CLK_FAMILY_UNKNOWN;
	unsigned int target_rate = 0;
	int resample_mode = params->resample_mode;

	target_rate = snd_clk_pick_available_rate(domain, requested_rate,
						  cap_rates, &target_family);

	if (target_family == SND_CLK_FAMILY_UNKNOWN || target_rate == 0) {
		return -EINVAL;
	}

	taskENTER_CRITICAL();
	if (clk_domains[domain].ref_cnt > 0 &&
	    clk_domains[domain].family != target_family) {
		taskEXIT_CRITICAL();
		return -EBUSY;
	}

	if (!snd_clkb_independent) {
		if (clk_domains[other].ref_cnt > 0 &&
		    clk_domains[other].family != target_family) {
			taskEXIT_CRITICAL();
			return -EBUSY;
		}
	}

	clk_domains[domain].family = target_family;
	clk_domains[domain].ref_cnt++;

	taskEXIT_CRITICAL();

	if (resample_mode != RESAMPLE_BY_USER) {
		resample_mode = RESAMPLE_BY_DRIVER;
	}

	if (resample_mode == RESAMPLE_BY_DRIVER) {
		if (target_rate != requested_rate) {
			if (params->src_rate == 0) {
				params->src_rate = requested_rate;
			}
			params->rate = target_rate;
		}
	} else {
		params->rate = target_rate;
	}

	dev->clk_domain = domain;
	dev->clk_family = target_family;
	dev->clk_rate = target_rate;

	return 0;
}

static void snd_clk_release(struct snd_platform_device *dev)
{
	if (!dev || dev->clk_domain >= SND_CLK_DOMAIN_MAX) {
		return;
	}

	taskENTER_CRITICAL();
	if (clk_domains[dev->clk_domain].ref_cnt > 0) {
		clk_domains[dev->clk_domain].ref_cnt--;
		if (clk_domains[dev->clk_domain].ref_cnt == 0 &&
		    !clk_domains[dev->clk_domain].locked) {
			clk_domains[dev->clk_domain].family =
				SND_CLK_FAMILY_UNKNOWN;
			clk_domains[dev->clk_domain].lock_rate = 0;
		}
	}
	taskEXIT_CRITICAL();

	dev->clk_domain = SND_CLK_DOMAIN_AUTO;
	dev->clk_family = SND_CLK_FAMILY_UNKNOWN;
	dev->clk_rate = 0;
}

static inline void __lock(struct snd_platform_device *dev)
{
	xSemaphoreTake(dev->mutex, portMAX_DELAY);
}

static inline void __unlock(struct snd_platform_device *dev)
{
	xSemaphoreGive(dev->mutex);
}

static int snd_hw_free(struct snd_soc_platform *platform,
		       struct snd_platform_device *dev);

static int snd_open(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct snd_soc_platform *platform = inode->i_private;
	struct snd_platform_device *dev = malloc(sizeof(*dev));

	if (!dev)
		return -ENOMEM;

	memset(dev, 0, sizeof(*dev));

	dev->mutex = xSemaphoreCreateMutex();
	if (!dev->mutex) {
		free(dev);
		return -ENOMEM;
	}

	if (ref_cnt == 0) {
		snd_clk_parse_policy();
		hc_clk_enable(AUDIO_CLK);
		hc_clk_enable(SPO_CLK);
		hc_clk_enable(DDP_SPO_CLK);
		hc_clk_enable(AUD_EXTI_1_BCLK_P1); //i2si bck enable
		hc_clk_enable(AUD_EXTI_SP_CLK_P1);//spi /ddpspi clk
		hc_clk_enable(AUD_EXTO_1_MCLK_P0); //i2so mclk output
		hc_clk_enable(AUD_EXTO_SP_CLK_P0); //spo /ddpspo clk
		hc_clk_enable(AUD_EXTO_HDMI_ADAC_1_BCLK_P0);//i2s bclk
		hc_clk_enable(AUD_EXTO_HDMI_ADAC_1_BCLK_P1);//i2s bclk
		hc_clk_enable(AUD_EXTO_HDMI_ADAC_1_BCLK_P2);//i2s bclk
		hc_clk_enable(AUD_HDMI_SP_CLK_P0);//hdmi-spo clk
		hc_clk_enable(AUD_HDMI_SP_CLK_P1);//hdmi-spo clk
		hc_clk_enable(HDMI_F128_LR_CLK);//hdmi-spo clk
		hc_clk_enable(AUD_PCMO_BCLK_CLK);//pcmo bclk
	}

	ref_cnt++;
	dev->platform = platform;
	dev->ntkey = -1;
	init_waitqueue_head(&dev->wait);
	dev->clk_domain = SND_CLK_DOMAIN_AUTO;
	dev->clk_family = SND_CLK_FAMILY_UNKNOWN;
	dev->clk_rate = 0;
	filep->f_priv = dev;

	return 0;
}

static int snd_close(struct file *filep)
{
	struct snd_platform_device *dev = filep->f_priv;
	__lock(dev);

	if (dev->configured) {
		if (dev->platform)
			snd_hw_free(dev->platform, dev);
	}

	//ref_cnt--;
	if (ref_cnt == 0) {
		hc_clk_disable(SPO_CLK);
		hc_clk_disable(DDP_SPO_CLK);
		hc_clk_disable(AUD_EXTI_1_BCLK_P1); //i2si bck enable
		hc_clk_disable(AUD_EXTI_SP_CLK_P1);//spi /ddpspi clk
		hc_clk_disable(AUD_EXTO_1_MCLK_P0); //i2so mclk output
		hc_clk_disable(AUD_EXTO_SP_CLK_P0); //spo /ddpspo clk
		hc_clk_disable(AUD_EXTO_HDMI_ADAC_1_BCLK_P0);//i2s bclk
		hc_clk_disable(AUD_EXTO_HDMI_ADAC_1_BCLK_P1);//i2s bclk
		hc_clk_disable(AUD_EXTO_HDMI_ADAC_1_BCLK_P2);//i2s bclk
		hc_clk_disable(AUD_HDMI_SP_CLK_P0);//hdmi-spo clk
		hc_clk_disable(AUD_HDMI_SP_CLK_P1);//hdmi-spo clk
		hc_clk_disable(HDMI_F128_LR_CLK);//hdmi-spo clk
		hc_clk_disable(AUD_PCMO_BCLK_CLK);//pcmo bclk
	}
	if (dev->ntkey > 0) {
		work_notifier_teardown(dev->ntkey);
	}

	wake_up(&dev->wait);

	__unlock(dev);

	vSemaphoreDelete(dev->mutex);
	free(dev);

	return 0;
}

static ssize_t snd_read(struct file *filep, char *buf, size_t size)
{
	return 0;
}

static ssize_t snd_write(struct file *filep, const char *buf, size_t size)
{
	return 0;
}

static int snd_get_base_cap(struct snd_soc_platform *platform,
			    struct snd_capability *cap,
			    bool include_card)
{
	struct snd_soc_dai *dai, *next;
	struct snd_capability tmp = { 0 };
	struct snd_soc_card *card = platform->card;
	bool first = true;

	if (cap == NULL)
		return -EINVAL;

	memset(cap, 0, sizeof(*cap));

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		if (!dai->driver->get_capability ||
		    dai->driver->get_capability(dai, &tmp))
			continue;

		if (first) {
			cap->rates = tmp.rates;
			cap->formats = tmp.formats;
			first = false;
		} else {
			cap->rates &= tmp.rates;
			cap->formats &= tmp.formats;
		}
	}

	if (include_card) {
		list_for_each_entry_safe (dai, next, &card->dais, head) {
			if (!dai->driver->get_capability ||
			    dai->driver->get_capability(dai, &tmp))
				continue;

			if (first) {
				cap->rates = tmp.rates;
				cap->formats = tmp.formats;
				first = false;
			} else {
				cap->rates &= tmp.rates;
				cap->formats &= tmp.formats;
			}
		}
	}

	return 0;
}

static int snd_get_cap(struct snd_soc_platform *platform,
		       struct snd_capability *cap)
{
	struct snd_capability base = { 0 };
	int domain = snd_get_domain(platform);
	int other = domain ^ 1;
	int family = SND_CLK_FAMILY_UNKNOWN;
	uint32_t family_mask = 0;
	uint32_t rate_flag = 0;

	if (cap == NULL)
		return -EINVAL;

	snd_get_base_cap(platform, &base, true);

	if (cap) {
		memcpy(cap, &base, sizeof(*cap));
		cap->resample_rates = base.rates;
		cap->resample_supported = 1;
	}

	taskENTER_CRITICAL();
	if (clk_domains[domain].locked || clk_domains[domain].ref_cnt > 0) {
		family = clk_domains[domain].family;
		rate_flag = snd_rate_to_flag(clk_domains[domain].lock_rate);
	} else if (clk_domains[other].locked || clk_domains[other].ref_cnt > 0) {
		family = clk_domains[other].family;
		rate_flag = 0;
	}
	taskEXIT_CRITICAL();

	family_mask = snd_family_mask(family);
	if (family_mask != 0) {
		if (rate_flag != 0 && (base.rates & rate_flag)) {
			cap->rates = rate_flag;
		} else {
			cap->rates = base.rates & family_mask;
		}
	}

	return 0;
}

static int snd_get_cap_platform_only(struct snd_soc_platform *platform,
				     struct snd_capability *cap)
{
	return snd_get_base_cap(platform, cap, false);
}

static int snd_hw_params(struct snd_soc_platform *platform,
			 struct snd_platform_device *dev,
			 struct snd_pcm_params *params)
{
	struct snd_soc_dai *dai, *next;
	struct snd_soc_card *card = platform->card;
	struct snd_capability cap = { 0 };
	unsigned int original_rate;
	int locked_domain = -1;
	int ret = -EFAULT;
	if (params == NULL)
		return -EINVAL;

	snd_clk_parse_policy();

	if (params->resample_mode != RESAMPLE_BY_USER) {
		params->resample_mode = RESAMPLE_BY_DRIVER;
	}
	if (params->clk_domain != SND_CLK_DOMAIN_AUTO &&
	    params->clk_domain >= SND_CLK_DOMAIN_MAX) {
		params->clk_domain = SND_CLK_DOMAIN_AUTO;
	}

	original_rate = params->rate;
	if (!snd_get_cap_platform_only(platform, &cap) && cap.rates) {
		/* cap is from platform-only */
	} else if (!snd_get_cap(platform, &cap) && cap.rates) {
		/* fallback to platform+card cap */
	}

	if (!snd_platform_no_clk(platform)) {
		int domain = (params->clk_domain == SND_CLK_DOMAIN_AUTO) ?
			snd_get_domain(platform) : params->clk_domain;
		int family = SND_CLK_FAMILY_UNKNOWN;
		int lock_ret = 0;
		unsigned int lock_rate = snd_clk_pick_available_rate(domain,
								     params->rate,
								     cap.rates,
								     &family);
		if (lock_rate == 0) {
			return -EINVAL;
		}
		lock_ret = snd_clk_lock_domain(domain, lock_rate);
		if (lock_ret) {
			return lock_ret;
		}
		locked_domain = domain;
	}

	if (!snd_platform_no_clk(platform)) {
		ret = snd_clk_prepare(platform, dev, params, cap.rates);
		if (ret)
			goto err_release_clk;

		if (original_rate != params->rate) {
			if (params->resample_mode == RESAMPLE_BY_DRIVER) {
				params->src_rate = original_rate;
			} else {
				params->periods = (params->periods * params->rate + original_rate - 1) /
									original_rate;
			}
		}
	} else {
		dev->clk_domain = SND_CLK_DOMAIN_AUTO;
		dev->clk_family = SND_CLK_FAMILY_UNKNOWN;
		dev->clk_rate = 0;
	}

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		if (!dai->driver->hw_params)
			continue;

		ret = dai->driver->hw_params(dai, params);
		if (ret)
			goto err_release_clk;
	}

	list_for_each_entry_safe (dai, next, &card->dais, head) {
		if (!dai->driver->hw_params)
			continue;

		ret = dai->driver->hw_params(dai,params);
		if (ret)
			goto err_release_clk;
	}

	ret = platform->driver->hw_params(platform, params);

	if (ret)
		goto err_release_clk;

	return 0;

err_release_clk:
	snd_clk_release(dev);
	if (locked_domain >= 0) {
		snd_clk_unlock_domain(locked_domain);
	}
	return ret;
}

static int snd_hw_free(struct snd_soc_platform *platform,
		       struct snd_platform_device *dev)
{
	struct snd_soc_dai *dai, *next;
	struct snd_soc_card *card = platform->card;
	int ret = -EFAULT;
	int domain = dev ? dev->clk_domain : SND_CLK_DOMAIN_AUTO;

	if (platform->driver->volume_mute) {
		platform->driver->volume_mute(platform, 1);
	}

	ret = platform->driver->trigger(platform, SND_TRIGGER_STOP);
	if (ret)
		goto out_release_clk;

	ret = platform->driver->hw_free(platform);

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		ret = dai->driver->trigger(dai, SND_TRIGGER_STOP);
		if (ret)
			goto out_release_clk;

		ret = dai->driver->hw_free(dai);
		if (ret)
			goto out_release_clk;
	}

	list_for_each_entry_safe (dai, next, &card->dais, head) {
		ret = dai->driver->trigger(dai, SND_TRIGGER_STOP);
		if (ret)
			goto out_release_clk;

		ret = dai->driver->hw_free(dai);
		if (ret)
			goto out_release_clk;
	}

out_release_clk:
	if (!snd_platform_no_clk(platform)) {
		snd_clk_release(dev);
		if (domain != SND_CLK_DOMAIN_AUTO) {
			snd_clk_unlock_domain(domain);
		}
	}
	return ret;
}

static int snd_start(struct snd_soc_platform *platform)
{
	struct snd_soc_dai *dai, *next;
	int ret = -EFAULT;

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		ret = dai->driver->trigger(dai, SND_TRIGGER_START);
		if (ret) {
			return ret;
		}
	}

	return platform->driver->trigger(platform, SND_TRIGGER_START);
}

static int snd_drop(struct snd_soc_platform *platform)
{
	struct snd_soc_dai *dai, *next;
	int ret = -EFAULT;

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		ret = dai->driver->trigger(dai, SND_TRIGGER_STOP);
		if (ret) {
			return ret;
		}
	}

	return platform->driver->trigger(platform, SND_TRIGGER_STOP);
}

static int snd_delay(struct snd_soc_platform *platform, snd_pcm_uframes_t *frames)
{
	if (!frames)
		return -EINVAL;

	return platform->driver->ioctl(platform, SND_IOCTL_DELAY, frames);
}

static int snd_drain(struct snd_soc_platform *platform)
{
	return platform->driver->ioctl(platform, SND_IOCTL_DRAIN, 0);
}

static int snd_pause(struct snd_soc_platform *platform)
{
	return platform->driver->trigger(platform, SND_TRIGGER_PAUSE_PUSH);
}

static int snd_resume(struct snd_soc_platform *platform)
{
	return platform->driver->trigger(platform, SND_TRIGGER_PAUSE_RELEASE);
}

static int snd_xfer(struct snd_soc_platform *platform, struct snd_xfer *xfer)
{
	snd_pcm_uframes_t frames = 0;

	frames = platform->driver->get_avail(platform);
	if (frames < xfer->frames)
		return -1;

	return platform->driver->transfer(platform, xfer);
}

static int snd_set_volume(struct snd_soc_platform *platform, uint8_t *pvol)
{
	return platform->driver->set_volume(platform, pvol);
}

static int snd_get_volume(struct snd_soc_platform *platform, uint8_t *pvol)
{
	return platform->driver->get_volume(platform, pvol);
}

static int snd_set_mute(struct snd_soc_platform *platform, bool mute)
{
	if (!platform->driver->mute)
		return -1;
	return platform->driver->mute(platform, mute);
}

static int snd_get_hw_info(struct snd_soc_platform *platform, struct snd_hw_info *hw_info)
{
	return platform->driver->get_hw_info(platform, hw_info);
}

static int snd_set_record(struct snd_soc_platform *platform, int kshm_buf_size)
{
	return platform->driver->set_record(platform, kshm_buf_size);
}

static int snd_free_record(struct snd_soc_platform *platform)
{
	return platform->driver->free_record(platform);
}

static int snd_ioctl_default(struct snd_soc_platform *platform,
	int cmd, unsigned long arg)
{
	struct snd_soc_dai *dai, *next;
	struct snd_soc_card *card = platform->card;
	int ret = -EFAULT;

	list_for_each_entry_safe (dai, next, &platform->dais, head) {
		if (!dai->driver->ioctl)
			continue;

		ret = dai->driver->ioctl(dai, cmd, (void *)arg);
		if (ret) {
			return ret;
		}
	}

	list_for_each_entry_safe (dai, next, &card->dais, head) {
		if (!dai->driver->ioctl)
			continue;

		ret = dai->driver->ioctl(dai, cmd, (void *)arg);
		if (ret) {
			return ret;
		}
	}

	ret = platform->driver->ioctl(platform, cmd, (void *)arg);

	return ret;
}

static int snd_ioctl(struct file *filep, int cmd, unsigned long arg)
{
	struct inode *inode = filep->f_inode;
	struct snd_soc_platform *platform = inode->i_private;
	struct snd_platform_device *dev = filep->f_priv;
	int ret = -EFAULT;

	__lock(dev);

	switch (cmd) {
	case SND_IOCTL_GETCAP: {
		ret = snd_get_cap(platform, (struct snd_capability *)arg);
		break;
	}
	case SND_IOCTL_HW_PARAMS: {
		ret = snd_hw_params(platform, dev, (struct snd_pcm_params *)arg);
		if (!ret) {
			dev->configured = 1;
		}
		break;
	}
	case SND_IOCTL_HW_FREE: {
		if (dev->configured) {
			ret = snd_hw_free(platform, dev);
			dev->configured = 0;
		}
		break;
	}
	case SND_IOCTL_START: {
		ret = snd_start(platform);
		break;
	}
	case SND_IOCTL_DROP: {
		ret = snd_drop(platform);
		break;
	}
	case SND_IOCTL_DELAY: {
		ret = snd_delay(platform, (uint32_t *)arg);
		break;
	}
	case SND_IOCTL_DRAIN: {
		ret = snd_drain(platform);
		break;
	}
	case SND_IOCTL_PAUSE: {
		ret = snd_pause(platform);
		break;
	}
	case SND_IOCTL_RESUME: {
		ret = snd_resume(platform);
		break;
	}
	case SND_IOCTL_XFER: {
		ret = snd_xfer(platform, (struct snd_xfer *)arg);
		break;
	}
	case SND_IOCTL_AVAIL_MIN: {
		dev->avail_min = *(snd_pcm_uframes_t *)arg;
		ret = 0;
		break;
	}
	case SND_IOCTL_SET_VOLUME: {
		ret = snd_set_volume(platform, (uint8_t *)arg);
		break;
	}
	case SND_IOCTL_GET_VOLUME: {
		ret = snd_get_volume(platform, (uint8_t *)arg);
		break;
	}
	case SND_IOCTL_SET_MUTE: {
		ret = snd_set_mute(platform, (bool)arg);
		break;
	}
	case SND_IOCTL_GET_HW_INFO: {
		ret = snd_get_hw_info(platform, (struct snd_hw_info *)arg);
		break;
	}
	case SND_IOCTL_SET_RECORD: {
		ret = snd_set_record(platform, (int)arg);
		break;
	}
	case SND_IOCTL_FREE_RECORD: {
		ret = snd_free_record(platform);
		break;
	}
	case SND_IOCTL_GET_CLK_INFO: {
		struct snd_clk_info *info = (struct snd_clk_info *)arg;
		struct snd_capability tmp = { 0 };
		int domain;

		if (!info) {
			ret = -EINVAL;
			break;
		}

		domain = (dev && dev->clk_domain < SND_CLK_DOMAIN_MAX) ?
			dev->clk_domain : snd_get_domain(platform);

		memset(info, 0, sizeof(*info));
		info->domain = domain;

		taskENTER_CRITICAL();
		info->family = clk_domains[domain].family;
		info->rate = clk_domains[domain].lock_rate;
		taskEXIT_CRITICAL();

		if (!snd_get_cap(platform, &tmp)) {
			info->resample_rates = tmp.resample_rates;
		}
		ret = 0;
		break;
	}
	default: {
		ret = snd_ioctl_default(platform, cmd, arg);
		break;
	}
	}

	__unlock(dev);

	return ret;
}

static void snd_wakeup_poll(void *arg, unsigned long param)
{
	struct snd_platform_device *dev = (struct snd_platform_device *)arg;

	wake_up(&dev->wait);
}

static int snd_poll(struct file *filep, poll_table *wait)
{
	struct inode *inode = filep->f_inode;
	struct snd_soc_platform *platform = inode->i_private;
	struct snd_platform_device *dev = filep->f_priv;
	snd_pcm_uframes_t frames = 0;
	struct work_notifier_s info = { 0 };
	int mask = 0;

	if (!dev)
		return POLLERR;

	__lock(dev);

	poll_wait(filep, &dev->wait, wait);

	frames = platform->driver->get_avail(platform);

	if (frames >= dev->avail_min) {
		if (dev->platform->direction == SND_STREAM_PLAYBACK)
			mask |= POLLOUT | POLLWRNORM;
		else
			mask |= POLLIN | POLLRDNORM;
	} else if (dev->ntkey <= 0) {
		info.evtype = SND_EVENT_AVAIL;
		info.qid = HPWORK;
		info.remote = false;
		info.oneshot = false;
		info.qualifier = platform;
		info.arg = dev;
		info.worker2 = snd_wakeup_poll;
		dev->ntkey = work_notifier_setup(&info);
	}

	__unlock(dev);

	return mask;
}

static const struct file_operations snd_fops = {
	.open = snd_open,
	.close = snd_close,
	.read = snd_read,
	.write = snd_write,
	.poll = snd_poll,
	.ioctl = snd_ioctl,
};

int snd_soc_register_dai(struct snd_soc_dai *dai)
{
	int res = 0;

	if (!dai || !dai->name || !dai->driver) {
		return -ENODEV;
	}

	if (dai->driver->probe) {
		res = dai->driver->probe(dai);
		if (res) {
			return res;
		}
	}

	taskENTER_CRITICAL();
	list_add_tail(&dai->head, &__dais);
	taskEXIT_CRITICAL();

	return res;
}

int snd_soc_unregister_dai(struct snd_soc_dai *dai)
{
	int res = 0;

	if (!dai || !dai->name || !dai->driver) {
		return -ENODEV;
	}

	if (dai->driver->remove) {
		res = dai->driver->remove(dai);
	}

	taskENTER_CRITICAL();
	list_del(&dai->head);
	taskEXIT_CRITICAL();

	return res;
}

int snd_soc_register_platform(struct snd_soc_platform *platform)
{
	struct snd_soc_dai *dai, *dcurr, *dnext;
	int res = 0;
	unsigned int i;

	if (!platform || !platform->name || !platform->driver) {
		return -ENODEV;
	}

	if (platform->driver->probe) {
		res = platform->driver->probe(platform);
		if (res) {
			return res;
		}
	}

	taskENTER_CRITICAL();

	list_add_tail(&platform->head, &__platforms);

	for (i = 0; i < platform->num_dailinks; i++) {
		dai = NULL;
		const char *name = platform->dailinks[i].name;
		list_for_each_entry_safe (dcurr, dnext, &__dais, head) {
			if (!strncmp(dcurr->name, name,
				     max(strlen(dcurr->name), strlen(name)))) {
				dai = dcurr;
				break;
			}
		}
		if (dai != NULL) {
			list_del(&dai->head);
			list_add_tail(&dai->head, &platform->dais);
		}
	}

	taskEXIT_CRITICAL();

	return res;
}

int snd_soc_unregister_platform(struct snd_soc_platform *platform)
{
	int res = 0;

	if (!platform || !platform->name || !platform->driver) {
		return -ENODEV;
	}

	if (platform->driver->remove) {
		res = platform->driver->remove(platform);
	}

	taskENTER_CRITICAL();
	list_del(&platform->head);
	taskEXIT_CRITICAL();

	return res;
}

int snd_soc_register_card(struct snd_soc_dai_link *links)
{
	struct snd_soc_dai *dai, *dcurr, *dnext;
	struct snd_soc_platform *platform, *pcurr, *pnext;
	struct snd_soc_card *card;
	int cardid = ffs(card_bitmap);
	unsigned int i;

	if (cardid == 0) {
		return -ENODEV;
	}

	cardid--;

	card = malloc(sizeof(*card));
	if (card == NULL) {
		return -ENOMEM;
	} else {
		INIT_LIST_HEAD(&card->dais);
		INIT_LIST_HEAD(&card->platforms);
		card->id = cardid;
		card_bitmap &= ~BIT(cardid);
	}

	taskENTER_CRITICAL();
	for (i = 0; i < links->num_dais; i++) {
		dai = NULL;
		const char *name = links->dais[i].name;
		list_for_each_entry_safe (dcurr, dnext, &__dais, head) {
			if (!strncmp(dcurr->name, name,
				     max(strlen(dcurr->name), strlen(name)))) {
				dai = dcurr;
				break;
			}
		}
		if (dai != NULL) {
			list_del(&dai->head);
			list_add_tail(&dai->head, &card->dais);
		}
	}

	for (i = 0; i < links->num_platforms; i++) {
		platform = NULL;
		const char *name = links->platforms[i].name;
		list_for_each_entry_safe (pcurr, pnext, &__platforms, head) {
			if (!strncmp(pcurr->name, name,
				     max(strlen(pcurr->name), strlen(name)))) {
				platform = pcurr;
				break;
			}
		}
		if (platform != NULL) {
			list_del(&platform->head);
			list_add_tail(&platform->head, &card->platforms);
		}
	}
	taskEXIT_CRITICAL();

	list_for_each_entry_safe (pcurr, pnext, &card->platforms, head) {
		char *name = NULL;

		asprintf(&name, "/dev/sndC%d%s", cardid, pcurr->devname);
		pcurr->card = card;
		register_driver(name, &snd_fops, 0666, pcurr);
	}

	return 0;
}

int snd_soc_unregister_card(struct snd_soc_card *card)
{
	return 0;
}
