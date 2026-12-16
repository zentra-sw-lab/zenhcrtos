/* actions_public.hpp */
#ifndef __ACTIONS_PUBLIC_HPP__
#define __ACTIONS_PUBLIC_HPP__

extern "C" {
#include "actions_public.h"
}

#include <hsvc/hsvc_api.hpp>

HsvcChipId actions_get_chip_id(void);
void action_set_pq(int pq_sel);
void action_import_pq_data(char *pq_file);
void action_import_pq_data_from_mount(const char *mount_point);
void action_set_pq_sharpness(int sel);

#endif
