/// Copyright 2018-2023 Piotr Grygorczuk <grygorek@gmail.com>
///
/// Permission is hereby granted, free of charge, to any person obtaining a copy
/// of this software and associated documentation files (the "Software"), to deal
/// in the Software without restriction, including without limitation the rights
/// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
/// copies of the Software, and to permit persons to whom the Software is
/// furnished to do so, subject to the following conditions:
///
/// The above copyright notice and this permission notice shall be included in all
/// copies or substantial portions of the Software.
///
/// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
/// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
/// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
/// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
/// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
/// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
/// THE SOFTWARE.

#ifndef FREERTOS_THREAD_ATTRIBUTES_H__
#define FREERTOS_THREAD_ATTRIBUTES_H__

#include <freertos/FreeRTOS.h>

#ifdef configDEFAULT_STD_THREAD_STACK_SIZE
#define FREERTOS_STD_THREAD_DEFAULT_STACK_WORD_COUNT configDEFAULT_STD_THREAD_STACK_SIZE
#else
#define FREERTOS_STD_THREAD_DEFAULT_STACK_WORD_COUNT 512U
#endif

namespace free_rtos_std
{

  struct attributes
  {
    // Name length limit is defined by configMAX_TASK_NAME_LEN
    const char *taskName;
    configSTACK_DEPTH_TYPE stackWordCount;
    UBaseType_t priority;

    constexpr attributes(const char *name = "Task",
        configSTACK_DEPTH_TYPE stackWords = FREERTOS_STD_THREAD_DEFAULT_STACK_WORD_COUNT,
        UBaseType_t taskPriority = portPRI_TASK_NORMAL)
        : taskName(name), stackWordCount(stackWords), priority(taskPriority)
    {
    }
  };

//  constexpr attributes attr_stack_size(configSTACK_DEPTH_TYPE size) { return {.stackWordCount = size}; }
//  constexpr attributes attr_priority(UBaseType_t priority) { return {.priority = priority}; }
//  constexpr attributes attr_name(const char *n) { return {.taskName = n}; }
  constexpr attributes attr_stack_size(configSTACK_DEPTH_TYPE size)
  {
    return attributes("Task", size, portPRI_TASK_NORMAL);
  }
  constexpr attributes attr_priority(UBaseType_t priority)
  {
    return attributes("Task", FREERTOS_STD_THREAD_DEFAULT_STACK_WORD_COUNT, priority);
  }
  constexpr attributes attr_name(const char *n)
  {
    return attributes(n, FREERTOS_STD_THREAD_DEFAULT_STACK_WORD_COUNT, portPRI_TASK_NORMAL);
  }
}

#endif // FREERTOS_THREAD_ATTRIBUTES_H__
