/*
 * Copyright (c) 2020 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/**
 * @addtogroup hilog
 * @{
 *
 * @brief Provides logging functions.
 *
 * You can use this module to log code execution and locate code exceptions if any.
 * This module collects, filters out, buffers, forwards, formats, and performs flow control on logs.
 *
 * @since 1.0
 * @version 1.0
 */

/**
 * @file hiview_log.h
 *
 * @brief Defines functions of the logging module.
 *
 * You can use these functions to output logs to locate code exceptions if any.
 * Ensure that only valid logs are selected for output. If excessive logs are to be output or log levels specified
 * for output are improper, flow control will be performed on logs and key logs may be filtered out.
 * To reduce the OHOS resource usage, you need to register the information about modules requiring log output
 * with the logging system before outputting logs. Logging functions for different levels (for example,
 * {@link HILOG_LV_DEBUG}) are provided for ease in selecting logs at your desired level.
 *
 * @since 1.0
 * @version 1.0
 */

#ifndef HOS_LITE_HIVIEW_LOG_H
#define HOS_LITE_HIVIEW_LOG_H

#include "ohos_types.h"

#include <stdio.h>

#define HILOG_LV_INFO    1
#define HILOG_LV_ERROR   2

#if HILOG_COMPILE_LEVEL <= HILOG_LV_INFO
#define HILOG_INFO(mod, fmt, ...) printf("[samgr]"fmt"\r\n", ##__VA_ARGS__)
#else
#define HILOG_INFO(mod, fmt, ...) do {} while(0)
#endif

#if HILOG_COMPILE_LEVEL <= HILOG_LV_ERROR
#define HILOG_ERROR(mod, fmt, ...) printf("[samgr]"fmt"\r\n", ##__VA_ARGS__)
#else
#define HILOG_ERROR(mod, fmt, ...) do {} while (0)
#endif

#endif /* End of #ifndef HOS_LITE_HIVIEW_LOG_H */
/** @} */
