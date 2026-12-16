#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "cast_com.h"
#include "hsvc_com_inner.h"

#ifdef __linux__
void CastGetSndDevsParam(int *devs)
{
	char avSndPath[] = {"/proc/device-tree/hcrtos/spdif-out/status"};
	char string[32] = {0};
	int fd = open(avSndPath, O_RDONLY);
	if(fd >= 0){
		read(fd, string, sizeof(string));
		close(fd);
	}


	if (!strcmp(string, "okay")) {
		*devs |= AUDSINK_SND_DEVBIT_SPO;
	}
}

void CastSetAudDecForce(void)
{
    char path[] = {"/proc/device-tree/hcrtos/hdmi/status"};
    char string[32] = {0};
    if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
        int fd = open(path, O_RDONLY);
        if(fd >= 0){
            read(fd, string, sizeof(string));
            close(fd);
        }

        if (!strcmp(string, "okay")) {
            hccast_com_force_auddec_set(1);
        }
	}

}
#else
#include <kernel/lib/fdt_api.h>
void CastGetSndDevsParam(int *devs)
{
	int np;
	const char *st;
	np = fdt_node_probe_by_path("/hcrtos/spdif-out");
	if(np>=0)
	{
		fdt_get_property_string_index(np, "status", 0, &st);
		if (!strcmp(st, "okay"))
		{
			*devs |= AUDSINK_SND_DEVBIT_SPO;
		}
	}
}

void CastSetAudDecForce(void)
{
    int np;
    const char *st;
    if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
        np = fdt_node_probe_by_path("/hcrtos/hdmi");
        if(np>=0)
        {
            fdt_get_property_string_index(np, "status", 0, &st);
            if (!strcmp(st, "okay"))
            {
                hccast_com_force_auddec_set(1);
            }
        }
    }
}
#endif