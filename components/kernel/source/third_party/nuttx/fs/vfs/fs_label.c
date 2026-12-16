/****************************************************************************
 * fs/vfs/fs_label.c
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

#include <generated/br2_autoconf.h>

#include <errno.h>

#include <nuttx/errno.h>
#include <nuttx/fs/fs.h>

#include "../inode/inode.h"

int nx_fslabel(FAR const char *path, FAR const char *new_label,
               FAR char *latest_label)
{
  struct inode_search_s desc;
  FAR struct inode *inode;
  int ret;

  if (path == NULL || *path == '\0')
    {
      return -EINVAL;
    }

  if (new_label == NULL && latest_label == NULL)
    {
      return -EINVAL;
    }

  SETUP_SEARCH(&desc, path, true);
  ret = inode_find(&desc);
  if (ret < 0)
    {
      goto errout_with_search;
    }

  inode = desc.node;
  DEBUGASSERT(inode != NULL);

#ifndef CONFIG_DISABLE_MOUNTPOINT
  if (!INODE_IS_MOUNTPT(inode) || inode->u.i_mops == NULL)
    {
      ret = -ENOTSUP;
      goto errout_with_inode;
    }

  if (inode->u.i_mops->label == NULL)
    {
      ret = -ENOSYS;
      goto errout_with_inode;
    }

  ret = inode->u.i_mops->label(inode, new_label, latest_label);
  if (ret < 0)
    {
      goto errout_with_inode;
    }

  inode_release(inode);
  RELEASE_SEARCH(&desc);
  return OK;
#else
  ret = -ENOSYS;
  goto errout_with_inode;
#endif

errout_with_inode:
  inode_release(inode);
errout_with_search:
  RELEASE_SEARCH(&desc);
  return ret;
}

int fslabel(FAR const char *path, FAR const char *new_label,
            FAR char *latest_label)
{
  int ret;

  ret = nx_fslabel(path, new_label, latest_label);
  if (ret < 0)
    {
      set_errno(-ret);
      return VFS_ERROR;
    }

  return ret;
}
