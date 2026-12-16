/**
 * Weak empty: no strong def when CONFIG_HSVC_BT_AC6951C is off (or scene mgr off).
 */
#if !defined(CONFIG_HSVC_BT_AC6966YY)
__attribute__((weak)) void hsvc_sys_prop_mgr_reload_from_property(void)
{
}
#endif
