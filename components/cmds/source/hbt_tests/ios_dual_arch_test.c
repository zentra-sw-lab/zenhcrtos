#include <stdio.h>
#include <string.h>

#include "ios_dual_arch_test.h"

static void IosDualLog(const char *msg)
{
	printf("[iosdual] %s\n", msg);
}

static void IosDualRun(const char *cmd)
{
	printf("[iosdual] > %s\n", cmd);
	hbt_test_run_command(cmd);
}

static void IosDualGetToken(char **p, char *out, size_t out_len)
{
	char *s;
	size_t n = 0;

	if (out_len == 0)
		return;
	out[0] = '\0';
	if (p == NULL || *p == NULL)
		return;

	s = *p;
	while (*s == ' ' || *s == '\t')
		s++;
	while (*s != '\0' && *s != ' ' && *s != '\t' && n + 1 < out_len)
		out[n++] = *s++;
	out[n] = '\0';
	while (*s == ' ' || *s == '\t')
		s++;
	*p = s;
}

static void IosDualMakeCmd(char *buf, size_t len, const char *prefix, const char *arg)
{
	if (arg != NULL && arg[0] != '\0')
		snprintf(buf, len, "%s %s", prefix, arg);
	else
		snprintf(buf, len, "%s", prefix);
}

static void IosDualPrintHelp(void)
{
	IosDualLog("Usage: iosdual <subcmd> [args]");
	IosDualLog("  start [name] [disc]   configure BLE HID + passive Classic coexist test");
	IosDualLog("  reset [name] [disc]   unbond all, then run start");
	IosDualLog("  ui                    restore Classic discoverable for iPhone Settings UI");
	IosDualLog("  status                dump BLE HID, bonds, connections and scan mode");
	IosDualLog("  fallback <0|1>        toggle local active A2DP/HFP fallback");
	IosDualLog("Architecture:");
	IosDualLog("  BLE HID pairs first; Classic remains hidden until HID settles.");
	IosDualLog("  BLE HID advertises as <name>-BLE; Classic advertises as <name>.");
	IosDualLog("  After BLE pairing, Classic scan is restored and local A2DP/HFP fallback is enabled by default.");
}

static void IosDualStart(const char *name, const char *disc, int clear_bonds)
{
	char cmd[160];
	char ble_name[64];

	if (name == NULL || name[0] == '\0')
		name = "HBT-IOS-DUAL";
	if (disc == NULL || disc[0] == '\0')
		disc = "keyboard";
	snprintf(ble_name, sizeof(ble_name), "%s-BLE", name);

	IosDualLog("starting BLE HID + Classic coexist architecture");
	IosDualLog("Classic uses base name; BLE HID advertising uses base name with -BLE suffix.");
	IosDualLog("Classic active profile fallback is enabled because phone does not push profiles.");

	IosDualRun("init");
	IosDualRun("enable");
	IosDualRun("profile_autorestore 0");
	IosDualRun("dualprofilemode manual");
	if (clear_bonds)
		IosDualRun("unbond all");
	IosDualMakeCmd(cmd, sizeof(cmd), "setname", name);
	IosDualRun(cmd);
	IosDualRun("dualtest BT5");
	IosDualMakeCmd(cmd, sizeof(cmd), "setname", name);
	IosDualRun(cmd);

	IosDualMakeCmd(cmd, sizeof(cmd), "hudihid adv_name_set", ble_name);
	IosDualRun(cmd);
	IosDualMakeCmd(cmd, sizeof(cmd), "hudihid disc_set", disc);
	IosDualRun(cmd);

	IosDualRun("hudihid classic_keep 1");
	IosDualRun("hudihid classic_fallback 1");
	IosDualRun("hudihid dual_flags 0");

	IosDualRun("setcod");
	snprintf(cmd, sizeof(cmd), "eirset %s 0x110A 0x110B 0x110E 0x111E 0x111F 0x1200", name);
	IosDualRun(cmd);
	IosDualRun("io 3");
	IosDualRun("bleio 3");
	IosDualRun("bleadvertisestop");
	IosDualRun("hudihid rf_on");

	IosDualLog("next: pair BLE HID name with -BLE suffix from iPhone first.");
	IosDualLog("after BLE pairing success, select the Classic base-name device for audio.");
	IosDualLog("pass criteria: BLE remains connected, then Classic A2DP/HFP/AVRCP connects via local fallback.");
}

void DoIosdual(char *p)
{
	char sub[32];
	char name[48];
	char disc[24];

	IosDualGetToken(&p, sub, sizeof(sub));
	if (sub[0] == '\0' || strcmp(sub, "help") == 0) {
		IosDualPrintHelp();
		return;
	}

	if (strcmp(sub, "start") == 0 || strcmp(sub, "reset") == 0) {
		IosDualGetToken(&p, name, sizeof(name));
		IosDualGetToken(&p, disc, sizeof(disc));
		IosDualStart(name, disc, strcmp(sub, "reset") == 0);
		return;
	}

	if (strcmp(sub, "ui") == 0) {
		IosDualLog("restoring Classic discoverable/connectable for iPhone UI selection");
		IosDualRun("hudihid classic_keep 1");
		IosDualRun("hudihid classic_fallback 1");
		IosDualRun("discoverable 2");
		IosDualRun("getname");
		IosDualRun("getaddr");
		return;
	}

	if (strcmp(sub, "status") == 0) {
		IosDualRun("hudihid status_get");
		IosDualRun("connlist");
		IosDualRun("bonded");
		IosDualRun("getscanmode");
		IosDualRun("isbleadv");
		return;
	}

	if (strcmp(sub, "fallback") == 0) {
		char arg[8];
		char cmd[48];

		IosDualGetToken(&p, arg, sizeof(arg));
		IosDualMakeCmd(cmd, sizeof(cmd), "hudihid classic_fallback", arg);
		IosDualRun(cmd);
		return;
	}

	IosDualLog("unknown subcmd; run: iosdual help");
}
