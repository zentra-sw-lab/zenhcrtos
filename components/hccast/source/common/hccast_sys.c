#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HC_RTOS
#include <cpu_func.h>
#endif

#include <hccast_log.h>
#include <hccast_sys.h>

static unsigned char m_backup_cpu_freq_gov_mode = 0xff;

int hccast_sys_enter_cpu_freq_gov_mode(void)
{
#ifdef HC_RTOS
    m_backup_cpu_freq_gov_mode = get_cpu_freq_gov_mode();
    set_cpu_freq_gov_mode(CPU_FREQ_GOV_USERSPACE);
#endif    
    return 0;
}

int hccast_sys_leave_cpu_freq_gov_mode(void)
{
#ifdef HC_RTOS
    if (m_backup_cpu_freq_gov_mode > CPU_FREQ_GOV_CONSERVATIVE)
    {
        return -1;
    }	
	
    set_cpu_freq_gov_mode(m_backup_cpu_freq_gov_mode);
    m_backup_cpu_freq_gov_mode = 0xff;
#endif
    return 0;    
}
