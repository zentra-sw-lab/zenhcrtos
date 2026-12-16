#include <generated/br2_autoconf.h>
#include <sys/unistd.h>

extern uint32_t global_sampl_times;

#ifdef CONFIG_SOC_HC16XX
#include "hc_16xx_key_adc.c"
#elif defined(CONFIG_SOC_HC15XX)
#include "hc_15xx_key_adc.c"
#elif defined(CONFIG_SOC_HC17XX)
#include "hc_17xx_key_adc.c"
#endif

