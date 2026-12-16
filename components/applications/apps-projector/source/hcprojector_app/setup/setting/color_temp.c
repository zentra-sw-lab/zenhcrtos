#include "app_config.h"

#include "factory_setting.h"
#include "setup.h"

extern int color_temp_apply_backend(int mode);

int set_color_temperature(int mode)
{
    int ret = 0;

    projector_set_some_sys_param(P_COLOR_TEMP, mode);
#ifdef HC_FACTORY_TEST
    factory_set_some_sys_param(P_COLOR_TEMP, mode);
#endif
    projector_sys_param_save();

#if defined(APP_SOC_HC16XX) || defined(APP_SOC_HC17XX)
    ret = color_temp_apply_backend(mode);
    if (ret != 0)
        return ret;
#endif

    return 0;
}
