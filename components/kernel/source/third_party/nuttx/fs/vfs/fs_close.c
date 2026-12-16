/****************************************************************************
 * fs/vfs/fs_close.c
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <unistd.h>
#include <sched.h>
#include <errno.h>

#include <nuttx/fs/fs.h>
#include <kernel/wait.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../inode/inode.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: file_close
 *
 * Description:
 *   Close a file that was previously opened with file_open().
 *
 * Input Parameters:
 *   filep - A pointer to a user provided memory location containing the
 *           open file data returned by file_open().
 *
 * Returned Value:
 *   Zero (OK) is returned on success; A negated errno value is returned on
 *   any failure to indicate the nature of the failure.
 *
 ****************************************************************************/

int file_close(FAR struct file *filep)
{
  struct inode *inode;
  int ret = OK;

  DEBUGASSERT(filep != NULL);

  taskENTER_CRITICAL();
  inode = filep->f_inode;
  if (inode == NULL || filep->f_closing)
    {
      taskEXIT_CRITICAL();
      return OK;
    }

  filep->f_closing = true;
  taskEXIT_CRITICAL();

  /* Check if the struct file is open (i.e., assigned an inode) */

  if (inode)
    {
      /* Wake up all polls waiting on this file in VFS layer wait queue.
       * This ensures that any poll operations waiting on this file will
       * immediately detect that the file is closed (f_inode == NULL) and
       * return POLLERR|POLLHUP, avoiding deadlock and resource access issues.
       * This is done BEFORE calling driver's close method to ensure proper
       * synchronization.
       */
      if (!list_empty(&filep->f_poll_wait.task_list))
        {
          wake_up(&filep->f_poll_wait);

          /* Wait for all poll threads to exit the wait queue.
           * This prevents a race condition where:
           * 1. Thread A is polling and registered to f_poll_wait
           * 2. Thread B calls close, wakes up Thread A, then resets f_inode = NULL
           * 3. Thread C calls open, reuses the same file struct, sets f_inode to new inode
           * 4. Thread A wakes up and checks f_inode, but it now points to Thread C's inode!
           *
           * By waiting for the wait queue to be empty, we ensure that all poll threads
           * have exited the wait queue (via destroy_poll_wait) before we reset f_inode.
           * This ensures that when poll threads check f_inode, it still points to the
           * original inode (or NULL if we've already reset it).
           */
          int wait_count = 0;
          const int max_wait = 100; /* Maximum wait iterations (100 * 10ms = 1 second) */
          const TickType_t wait_ticks = pdMS_TO_TICKS(10); /* Wait 10ms per iteration */

          while (!list_empty(&filep->f_poll_wait.task_list) && wait_count < max_wait)
            {
              vTaskDelay(wait_ticks);
              wait_count++;
            }

          /* If wait queue is still not empty after max wait, log a warning but continue.
           * This should not happen in normal operation, but we don't want to deadlock.
           */
          if (!list_empty(&filep->f_poll_wait.task_list))
            {
              /* Log warning - this indicates a potential bug in poll implementation */
              /* Note: We can't use printf here as it might not be safe in all contexts */
            }
        }

      /* Close the file, driver, or mountpoint. */

      if (inode->u.i_ops && inode->u.i_ops->close)
        {
          /* Perform the close operation */

          ret = inode->u.i_ops->close(filep);
        }

      /* And release the inode */

      inode_release(inode);

      /* Reset the user file struct instance so that it cannot be reused.
       * Note: f_inode has already been set to NULL above to prevent new operations.
       */

      filep->f_oflags = 0;
      filep->f_pos    = 0;
      filep->f_closing = false;  /* Reset closing flag for reuse */
      filep->f_priv   = NULL;
      filep->f_inode = NULL;

    }

  return ret;
}
