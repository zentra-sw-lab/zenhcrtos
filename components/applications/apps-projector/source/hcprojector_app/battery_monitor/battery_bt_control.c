#include "pmu.h"
#include <stdio.h>

#include "com_api.h"

#ifdef BLUETOOTH_SUPPORT
#include "bluetooth.h"
#endif

/**
 * @brief 
 * 
 * @param period_ns :PWM frequency
 * @param duty_pct  :PWM duty cycle
 */
void battery_bt_control_pwm(int period_ns, int duty_pct)
{
#ifdef BLUETOOTH_SUPPORT
    #ifdef BT_AC6956C_GX
    if (g_bt_hdl)
    {
        int pinpad=13;
        hudi_bluetooth_extio_func_e func=HUDI_BLUETOOTH_EXTIO_FUNC_PWM;
        hudi_bluetooth_extio_func_set(g_bt_hdl, pinpad, func);
        hudi_bluetooth_extio_pwm_set(g_bt_hdl, HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB2, period_ns, 100 - duty_pct);
    }
    #endif 
#endif
}

