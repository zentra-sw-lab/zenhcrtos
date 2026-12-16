/*
 * Compatibility exports for older prebuilt gadget libraries.
 *
 * Some prebuilt libusbgadgetdrv variants export the misspelled
 * get_config_usb_uac_gadget_mircophone_* weak symbols while UAC1 users refer
 * to get_config_usb_uac_gadget_microphone_*. Keep weak definitions here so
 * composite demo links even when libkernel.a was not rebuilt with UAC1 config.
 */

__attribute__((weak)) int get_config_usb_uac_gadget_microphone_channel(void)
{
#ifdef BR2_USBGADGETDRIVER_UAC1_MICROPHONE_DISABLE
	return 0;
#elif defined(BR2_USBGADGETDRIVER_UAC1_MICROPHONE_MONO)
	return 0x1;
#elif defined(BR2_USBGADGETDRIVER_UAC1_MICROPHONE_STEREO)
	return 0x3;
#else
	return 0x3;
#endif
}

__attribute__((weak)) int get_config_usb_uac_gadget_microphone_srate(void)
{
#ifdef BR2_USBGADGETDRIVER_UAC1_MICROPHONE_SRATE
	return BR2_USBGADGETDRIVER_UAC1_MICROPHONE_SRATE;
#else
	return 48000;
#endif
}

__attribute__((weak)) int get_config_usb_uac_gadget_microphone_bitdepth(void)
{
#ifdef BR2_USBGADGETDRIVER_UAC1_MICROPHONE_BITDEPTH_8_BITS
	return 8;
#elif defined(BR2_USBGADGETDRIVER_UAC1_MICROPHONE_BITDEPTH_16_BITS)
	return 16;
#elif defined(BR2_USBGADGETDRIVER_UAC1_MICROPHONE_BITDEPTH_24_BITS)
	return 24;
#elif defined(BR2_USBGADGETDRIVER_UAC1_MICROPHONE_BITDEPTH_32_BITS)
	return 32;
#else
	return 16;
#endif
}
