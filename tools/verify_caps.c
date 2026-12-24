// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

int main(void) {
    drmDevicePtr devs[16];
    int n = drmGetDevices2(0, devs, 16);
    printf("drmGetDevices2 count = %d\n", n);
    for (int i = 0; i < n; i++) {
        printf("  dev[%d] bustype=%d primary=%s render=%s\n",
               i, devs[i]->bustype,
               (devs[i]->available_nodes & (1 << DRM_NODE_PRIMARY)) ? devs[i]->nodes[DRM_NODE_PRIMARY] : "none",
               (devs[i]->available_nodes & (1 << DRM_NODE_RENDER))  ? devs[i]->nodes[DRM_NODE_RENDER]  : "none");
    }
    drmFreeDevices(devs, n);

    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("open card0"); return 1; }
    uint64_t dumb=0, prime=0, vblank_crtc=0, mono=0, mod=0;
    drmGetCap(fd, DRM_CAP_DUMB_BUFFER, &dumb);
    drmGetCap(fd, DRM_CAP_PRIME, &prime);
    drmGetCap(fd, DRM_CAP_CRTC_IN_VBLANK_EVENT, &vblank_crtc);
    drmGetCap(fd, DRM_CAP_TIMESTAMP_MONOTONIC, &mono);
    drmGetCap(fd, DRM_CAP_ADDFB2_MODIFIERS, &mod);
    int rc_univ = drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
    int rc_atom = drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
    printf("CAPS: dumb=%llu prime=0x%llx(import=%d,export=%d) crtc_vblank=%llu monotonic=%llu modifiers=%llu universal_rc=%d atomic_rc=%d\n",
           (unsigned long long)dumb, (unsigned long long)prime,
           !!(prime & DRM_PRIME_CAP_IMPORT), !!(prime & DRM_PRIME_CAP_EXPORT),
           (unsigned long long)vblank_crtc, (unsigned long long)mono,
           (unsigned long long)mod, rc_univ, rc_atom);
    close(fd);
    return (n > 0 && dumb && (prime & DRM_PRIME_CAP_IMPORT) && vblank_crtc && mono && mod && rc_univ == 0 && rc_atom == 0) ? 0 : 2;
}
