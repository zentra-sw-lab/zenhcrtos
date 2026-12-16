if(HSVC_MP5_INPUT)
    target_compile_definitions(hsvc PRIVATE CONFIG_HSVC_MP5_INPUT=1)
    target_sources(hsvc PRIVATE
        MP5/input/mp5_input_service.c
        MP5/input/mp5_input_touch.c
        MP5/input/mp5_input_hold.c)
endif()
