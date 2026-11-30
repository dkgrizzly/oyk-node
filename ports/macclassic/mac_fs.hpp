/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_MAC_FS_HPP
#define OYK_MAC_FS_HPP

#include "oyk_portable.hpp"

/*
 * Native Classic Macintosh HFS File Manager Hooks
 * Implemented using DirCreate, HDelete, HGetVol, and PBGetCatInfoSync
 * so Retro68 builds create real HFS folders instead of stubbing -1.
 */

extern "C" {
int oyk_mac_mkdir(const char* path);
int oyk_mac_rmdir(const char* path);
int oyk_mac_is_regular_file(const char* path);
int oyk_mac_is_directory(const char* path);
void* oyk_mac_opendir(const char* dir_path);
int oyk_mac_readdir(void* dir_handle, char* name_out, size_t name_sz,
                    int* is_dir_out, oyk_u32* size_out);
void oyk_mac_closedir(void* dir_handle);
void oyk_mac_set_text_file_type(const char* path);
}

#endif /* OYK_MAC_FS_HPP */
