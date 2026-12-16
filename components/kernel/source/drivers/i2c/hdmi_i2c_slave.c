#include <generated/br2_autoconf.h>
#include <sys/unistd.h>

#if defined(CONFIG_SOC_HC16XX)
#include "hc16_hdmi_i2c_slave/hc16_hdmi_i2c_slave.c"
#elif defined(CONFIG_SOC_HC17XX)
#include "hc17_hdmi_i2c_slave/hc17_hdmi_i2c_slave.c"
#endif
