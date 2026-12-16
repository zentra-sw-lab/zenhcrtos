if (HSVC_SCENE_LOCAL_MP)
	file(GLOB SCENE_SRC
		hsvcScene/localMediaPlay/local_mp_api.cpp
		hsvcScene/localMediaPlay/local_mp_av.cpp
		hsvcScene/localMediaPlay/local_mp_fmgr.cpp
		hsvcScene/localMediaPlay/hsvc_local_mp_vars_interface.cpp
	)
	target_sources(hsvc PRIVATE ${SCENE_SRC})
endif()

if (HSVC_SCENE_SYS_PROP_MGR)
	file(GLOB SCENE_SRC
		hsvcScene/sysPropMgr/sys_prop_mgr.cpp
		hsvcScene/sysPropMgr/hsvc_sys_prop_mgr_var_interface.cpp
	)
	target_sources(hsvc PRIVATE ${SCENE_SRC})
endif()

if (HSVC_SCENE_CAR_PROP_MGR)
	file(GLOB SCENE_SRC
		hsvcScene/carPropMgr/car_prop_mgr.cpp
		hsvcScene/carPropMgr/hsvc_car_prop_mgr_var_interface.cpp
	)
	target_sources(hsvc PRIVATE ${SCENE_SRC})
endif()