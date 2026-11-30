/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "mac_fs.hpp"

#include <string.h>

#include <Files.h>
#include <Memory.h>

namespace {

struct OykMacDirHandle {
    short vref;
    long dir_id;
    short index;
};

void mc_fs_c2p(const char* src, Str255 dst) {
    if (!src) {
        dst[0] = 0;
        return;
    }
    size_t n = strlen(src);
    if (n > 255U) n = 255U;
    dst[0] = static_cast<unsigned char>(n);
    if (n > 0U) memcpy(dst + 1, src, n);
}

void mc_fs_p2c(ConstStr255Param src, char* dst, size_t cap) {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = static_cast<size_t>(src[0]);
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src + 1, n);
    dst[n] = '\0';
}

/* Uses static scratch buffers to stay light on the 68k application stack. */
void mc_fs_to_pstr(const char* path, Str255 out, char* norm_out, size_t norm_sz) {
    oyk_mac_normalize_hfs_path(path ? path : "", norm_out, norm_sz);
    mc_fs_c2p(norm_out, out);
}

short mc_fs_find_vol_vref(const char* vol_name, size_t vol_len) {
    static Str255 vname;
    if (!vol_name || vol_len == 0U || vol_len > 255U) return 0;
    for (short idx = 1; idx <= 16; ++idx) {
        ParamBlockRec vpb;
        memset(&vpb, 0, sizeof(vpb));
        vname[0] = 0;
        vpb.volumeParam.ioNamePtr = vname;
        vpb.volumeParam.ioVolIndex = idx;
        if (PBGetVInfoSync(&vpb) != noErr) break;
        if (static_cast<size_t>(vname[0]) == vol_len) {
            size_t i = 0U;
            for (; i < vol_len; ++i) {
                char a = vol_name[i];
                char b = static_cast<char>(vname[1U + i]);
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + ('a' - 'A'));
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + ('a' - 'A'));
                if (a != b) break;
            }
            if (i == vol_len) {
                return vpb.volumeParam.ioVRefNum;
            }
        }
    }
    return 0;
}

int mc_fs_resolve_dir(const char* path, short* out_vref, long* out_dir_id) {
    static char norm[192];
    static Str255 pname;
    if (!path || !path[0]) return 0;
    mc_fs_to_pstr(path, pname, norm, sizeof(norm));
    if (norm[0] == '\0' || strcmp(norm, ":") == 0) {
        WDPBRec wpb;
        memset(&wpb, 0, sizeof(wpb));
        if (PBHGetVolSync(&wpb) == noErr) {
            if (out_vref) *out_vref = wpb.ioWDVRefNum;
            if (out_dir_id) *out_dir_id = wpb.ioWDDirID;
            return 1;
        }
        return 0;
    }

    short resolved_vref = 0;
    const char* col = (norm[0] != ':') ? strchr(norm, ':') : NULL;
    if (col) {
        resolved_vref = mc_fs_find_vol_vref(norm, static_cast<size_t>(col - norm));
        if (resolved_vref == 0) return 0;
        if (col[1] == '\0') {
            if (out_vref) *out_vref = resolved_vref;
            if (out_dir_id) *out_dir_id = 2L; /* fsRtDirID */
            return 1;
        }
    }

    CInfoPBRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr = pname;
    pb.dirInfo.ioVRefNum = 0;
    pb.dirInfo.ioFDirIndex = 0;
    pb.dirInfo.ioDrDirID = 0;
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    if ((pb.hFileInfo.ioFlAttrib & ioDirMask) == 0) return 0;

    if (!col) {
        WDPBRec wpb;
        memset(&wpb, 0, sizeof(wpb));
        if (PBHGetVolSync(&wpb) == noErr) {
            resolved_vref = wpb.ioWDVRefNum;
        }
    }
    if (out_vref) *out_vref = resolved_vref;
    if (out_dir_id) *out_dir_id = pb.dirInfo.ioDrDirID;
    return 1;
}

} // namespace

extern "C" {

int oyk_mac_mkdir(const char* path) {
    static char norm[192];
    static Str255 pname;
    if (!path || !path[0]) return -1;
    mc_fs_to_pstr(path, pname, norm, sizeof(norm));
    if (norm[0] == '\0' || strcmp(norm, ":") == 0) return 0;
    HParamBlockRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = pname;
    pb.fileParam.ioVRefNum = 0;
    pb.fileParam.ioDirID = 0;
    OSErr err = PBDirCreateSync(&pb);
    if (err == noErr) return 0;
    if (err == dupFNErr) {
        return oyk_mac_is_directory(norm) ? 0 : -1;
    }
    return -1;
}

int oyk_mac_rmdir(const char* path) {
    static char norm[192];
    static Str255 pname;
    if (!path || !path[0]) return -1;
    mc_fs_to_pstr(path, pname, norm, sizeof(norm));
    if (norm[0] == '\0' || strcmp(norm, ":") == 0) return -1;
    OSErr err = HDelete(0, 0, pname);
    return (err == noErr) ? 0 : -1;
}

int oyk_mac_is_directory(const char* path) {
    return mc_fs_resolve_dir(path, NULL, NULL);
}

int oyk_mac_is_regular_file(const char* path) {
    static char norm[192];
    static Str255 pname;
    if (!path || !path[0]) return 0;
    mc_fs_to_pstr(path, pname, norm, sizeof(norm));
    if (norm[0] == '\0' || strcmp(norm, ":") == 0) return 0;
    CInfoPBRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.hFileInfo.ioNamePtr = pname;
    pb.hFileInfo.ioVRefNum = 0;
    pb.hFileInfo.ioFDirIndex = 0;
    pb.hFileInfo.ioDirID = 0;
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    return ((pb.hFileInfo.ioFlAttrib & ioDirMask) == 0) ? 1 : 0;
}

void* oyk_mac_opendir(const char* dir_path) {
    short vref = 0;
    long dir_id = 0;
    if (!mc_fs_resolve_dir(dir_path, &vref, &dir_id)) return NULL;
    OykMacDirHandle* h = new OykMacDirHandle();
    if (!h) return NULL;
    h->vref = vref;
    h->dir_id = dir_id;
    h->index = 1;
    return h;
}

int oyk_mac_readdir(void* dir_handle, char* name_out, size_t name_sz,
                    int* is_dir_out, oyk_u32* size_out) {
    static Str255 entry_name;
    OykMacDirHandle* h = static_cast<OykMacDirHandle*>(dir_handle);
    if (!h) return 0;
    CInfoPBRec pb;
    memset(&pb, 0, sizeof(pb));
    entry_name[0] = 0;
    pb.hFileInfo.ioNamePtr = entry_name;
    pb.hFileInfo.ioVRefNum = h->vref;
    pb.hFileInfo.ioDirID = h->dir_id;
    pb.hFileInfo.ioFDirIndex = h->index;
    OSErr err = PBGetCatInfoSync(&pb);
    if (err != noErr) return 0;
    ++h->index;
    mc_fs_p2c(entry_name, name_out, name_sz);
    int is_dir = ((pb.hFileInfo.ioFlAttrib & ioDirMask) != 0) ? 1 : 0;
    if (is_dir_out) *is_dir_out = is_dir;
    if (size_out) *size_out = is_dir ? 0UL : static_cast<oyk_u32>(pb.hFileInfo.ioFlLgLen);
    return 1;
}

void oyk_mac_closedir(void* dir_handle) {
    OykMacDirHandle* h = static_cast<OykMacDirHandle*>(dir_handle);
    if (h) delete h;
}

void oyk_mac_set_text_file_type(const char* path) {
    static char norm[192];
    static Str255 pname;
    if (!path || !path[0]) return;
    mc_fs_to_pstr(path, pname, norm, sizeof(norm));
    if (norm[0] == '\0' || strcmp(norm, ":") == 0) return;
    HParamBlockRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = pname;
    pb.fileParam.ioVRefNum = 0;
    pb.fileParam.ioFDirIndex = 0;
    pb.fileParam.ioDirID = 0;
    if (PBHGetFInfoSync(&pb) == noErr) {
        pb.fileParam.ioFlFndrInfo.fdType = 0x54455854UL;    /* 'TEXT' */
        pb.fileParam.ioFlFndrInfo.fdCreator = 0x74747874UL; /* 'ttxt' (TeachText / SimpleText) */
        pb.fileParam.ioDirID = 0;
        (void)PBHSetFInfoSync(&pb);
    }
}

} // extern "C"
