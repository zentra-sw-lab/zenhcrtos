// SPDX-License-Identifier: GPL-2.0+
// Keytable for hcdemo Remote Controller
//
// Copyright © 2021 HiChip Semiconductor Co., Ltd.
//              http://www.hichiptech.com

#include <kernel/module.h>
#include <kernel/io.h>

#include <hcuapi/input-event-codes.h>
#include <hcuapi/rc-proto.h>
#include "../rc-map.h"

static struct rc_map_table hccarmp5_c10[] = {

	/*  0x1c   0x3   0x42  0x8  *
	 * POWER  AUDIO  SAT   MUTE *
	 *                          */
	{ 0xef1c, KEY_POWER },
	{ 0x03, KEY_AUDIO },
	{ 0x42, KEY_SAT   },
	{ 0x08, KEY_MUTE  },

	/*  0x55    0x51       0x5e *
	 * ZOOM    TIMESHIFT   SUB  *
	 *                          */
	{ 0xef08, KEY_ZOOM     },
	{ 0x51, KEY_TIME     },
	{ 0xef04, KEY_SUBTITLE },

	/*  0x5a    0x52     0x5d *
	 * TV/RADIO TTX   FILELIST  *
	 *                          */
	{ 0x5a, KEY_TV   },
	{ 0x52, KEY_TEXT },
	{ 0x5d, KEY_LIST },

	/*  0x18           0x17  *
	 * MENU           EXIT   *
	 *                       */
	{ 0xef1f, KEY_MENU },
	{ 0x17, KEY_EXIT },

	/*          0x1a          *
	 *           Up           *
	 *                        *
	 *  0x47    0x06    0x07  *
	 *  Left     Ok     Right *
	 *                        *
	 *         0x48           *
	 *         Down           *
	 *                        */
	{ 0xef01, KEY_LEFT  },
	{ 0xef1e, KEY_UP    },
	{ 0xef03, KEY_RIGHT },
	{ 0xef06, KEY_DOWN  },
	{ 0xef02, KEY_OK },
	{ 0xef05, KEY_PAGEUP },
	{ 0xef07, KEY_PAGEDOWN },


	
	/*  0x49           0xa  *
	 * EPG           INFO   *
	 *                      */
//	{ 0x49, KEY_EPG  },
	{ 0x0a, KEY_INFO },

	/*  0x54    0x16    0x15  *
	 *   1       2       3    *
	 *                        *
	 *  0x50    0x12    0x11  *
	 *   4       5       6    *
	 *                        *
	 *  0x4c    0xe    0xd    *
	 *   7       8       9    *
	 *                        */
	{ 0xef0c, KEY_NUMERIC_1 },
	{ 0xef0d, KEY_NUMERIC_2 },
	{ 0xef0e, KEY_NUMERIC_3 },
	{ 0xef10, KEY_NUMERIC_4 },
	{ 0xef11, KEY_NUMERIC_5 },
	{ 0xef12, KEY_NUMERIC_6 },
	{ 0xef14, KEY_NUMERIC_7 },
	{ 0xef15, KEY_NUMERIC_8 },
	{ 0xef16, KEY_NUMERIC_9 },

	/*  0x10    0x41    0xc  *
	 * RECALL    FAV      0  *
	 *                       */
	{ 0xef0f, KEY_AGAIN     },
	{ 0xef13, KEY_FAVORITES },
	{ 0xef17, KEY_NUMERIC_0 },


	/*  0x09       0x05        0x4b   0x4f *
	 *  LEFTSHIFT RIGHTSHIFT PREVIOUS NEXT *
	 *                                     */
	{ 0xef09, KEY_LEFTSHIFT  },
	{ 0xef0b, KEY_RIGHTSHIFT },
	{ 0x4b, KEY_PREVIOUS   },
	{ 0x4f, KEY_NEXT       },

	/*  0x01  0x5f  0x19  0x58 *
	 *  PLAY PAUSE STOP RECORD *
	 *                         */
	{ 0x01, KEY_PLAY   },
	{ 0x5f, KEY_PAUSE  },
	{ 0x58, KEY_RECORD },

	/*  0x56  0x57  0x1f  0x5b *
	 *  RED  GREEN YELLO BLUE  *
	 *                         */
	{ 0x56, KEY_RED    },
	{ 0x57, KEY_GREEN  },
	{ 0x1f, KEY_YELLOW },
	{ 0x5b, KEY_BLUE   },
	{ 0xef00, KEY_MODE   },
	{ 0xef0a, KEY_SELECT },

	/*  0x14              0x13      *
	 *  KEY_VOLUMEUP KEY_VOLUMEDOWN *
	 *                              */
	{ 0x14, KEY_VOLUMEUP    },
	{ 0x13, KEY_VOLUMEDOWN  },


	//弯刀方控
	{ 0x40, KEY_RIGHTSHIFT }, //+
	{ 0x44, KEY_LEFTSHIFT },//-
	{ 0x09, KEY_OK },//Ok
	{ 0x47, KEY_PAGEUP },//《《
	{ 0x45, KEY_PAGEDOWN },//》》
	{ 0x07, KEY_MODE },//mode
	{ 0x46, KEY_ZOOM },//BND
	
	{ 0x15, KEY_BLUE }, //RPT
	{ 0x19, KEY_GREEN },//YINSHIP
	{ 0x0d, KEY_RECORD },//DH
	{ 0x43, KEY_RED },//JINGYING
	
	
	//长遥控器
	{ 0xef1d, KEY_RED },//CAM

	//MUTE在最上面的遥控器
	{ 0x150, KEY_RED },//MUTE
	{ 0x108, KEY_MODE },//MODE
	{ 0x15e, KEY_MENU },//MENU
	{ 0x11C, KEY_POWER },//POWER
	{ 0x107, KEY_RIGHTSHIFT },//VO+
	{ 0x113, KEY_LEFTSHIFT },//VO-
	{ 0x103, KEY_OK },//Ok
	{ 0x140, KEY_PAGEDOWN },//>>
	{ 0x141, KEY_PAGEUP },//《
	{ 0x101, KEY_AGAIN },//接电话
	{ 0x100, KEY_FAVORITES },//挂电话
	{ 0x10c, KEY_NUMERIC_0 },
	{ 0x14a, KEY_NUMERIC_1 },
	{ 0x106, KEY_NUMERIC_2 },
	{ 0x102, KEY_NUMERIC_3 },
	{ 0x10a, KEY_NUMERIC_4 },
	{ 0x146, KEY_NUMERIC_5 },
	{ 0x142, KEY_NUMERIC_6 },
	{ 0x149, KEY_NUMERIC_7 },
	{ 0x10b, KEY_NUMERIC_8 },
	{ 0x148, KEY_NUMERIC_9 },

};

static struct rc_map_list hccarmp5_c10_map = {
	.map = {
		.scan     = hccarmp5_c10,
		.size     = ARRAY_SIZE(hccarmp5_c10),
		.rc_proto = RC_PROTO_NEC,
		.name     = "rc-hccarmp5-c10",
	}
};

static int init_rc_map_hccarmp5_c10(void)
{
	return rc_map_register(&hccarmp5_c10_map);
}

module_system(rc_map_hccarmp5_c10, init_rc_map_hccarmp5_c10, NULL, 0)
