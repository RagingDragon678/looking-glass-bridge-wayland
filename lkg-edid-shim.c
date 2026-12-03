// lkg-edid-shim.c
// LD_PRELOAD shim for Looking Glass Bridge under XWayland.
// XWayland does not expose the monitor EDID property, so Bridge cannot
// identify the Looking Glass or read its calibration (stored in the EDID).
// This shim answers Bridge's RandR EDID requests with the real EDID bytes
// the kernel exposes at /sys/class/drm/card*-<output>/edid.
//
// Build:  gcc -shared -fPIC -O2 -o lkg-edid-shim.so lkg-edid-shim.c -ldl -lXrandr -lX11
// Run:    env LD_PRELOAD=$PWD/lkg-edid-shim.so ./LookingGlassBridge

#define _GNU_SOURCE
#include <dlfcn.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/extensions/Xrandr.h>

static int is_edid_atom(Display *dpy, Atom a) {
    if (a == None) return 0;
    char *name = XGetAtomName(dpy, a);
    if (!name) return 0;
    int r = strcmp(name, "EDID") == 0;
    XFree(name);
    return r;
}

// Look up the RandR output's name (e.g. "DP-2") and read the matching sysfs EDID.
static unsigned char *read_sysfs_edid(Display *dpy, RROutput output, size_t *len_out) {
    *len_out = 0;
    XRRScreenResources *res = XRRGetScreenResourcesCurrent(dpy, DefaultRootWindow(dpy));
    if (!res) return NULL;
    XRROutputInfo *info = XRRGetOutputInfo(dpy, res, output);
    if (!info) { XRRFreeScreenResources(res); return NULL; }

    char pattern[256];
    snprintf(pattern, sizeof pattern, "/sys/class/drm/card*-%s/edid", info->name);
    XRRFreeOutputInfo(info);
    XRRFreeScreenResources(res);

    glob_t g;
    if (glob(pattern, 0, NULL, &g) != 0) return NULL;

    unsigned char *buf = NULL;
    for (size_t i = 0; i < g.gl_pathc && !buf; i++) {
        FILE *f = fopen(g.gl_pathv[i], "rb");
        if (!f) continue;
        unsigned char tmp[4096];
        size_t n = fread(tmp, 1, sizeof tmp, f);
        fclose(f);
        if (n >= 128) {                      // a valid EDID is at least one 128-byte block
            buf = malloc(n);                 // Xlib frees property data with XFree() == free()
            if (buf) { memcpy(buf, tmp, n); *len_out = n; }
            // Log each path only once (Bridge polls every second).
            static char logged[8][256];
            int seen = 0;
            for (int k = 0; k < 8; k++) {
                if (strcmp(logged[k], g.gl_pathv[i]) == 0) { seen = 1; break; }
                if (logged[k][0] == '\0') {
                    snprintf(logged[k], sizeof logged[k], "%s", g.gl_pathv[i]);
                    fprintf(stderr, "[lkg-shim] serving %zu-byte EDID from %s\n", n, g.gl_pathv[i]);
                    seen = 1;
                    break;
                }
            }
            (void)seen;
        }
    }
    globfree(&g);
    return buf;
}

// Make sure "EDID" shows up in the output's property list.
Atom *XRRListOutputProperties(Display *dpy, RROutput output, int *nprop) {
    static Atom *(*real)(Display *, RROutput, int *) = NULL;
    if (!real) real = dlsym(RTLD_NEXT, "XRRListOutputProperties");
    Atom *props = real(dpy, output, nprop);

    Atom edid = XInternAtom(dpy, "EDID", False);
    for (int i = 0; props && i < *nprop; i++)
        if (props[i] == edid) return props;   // already present

    size_t len = 0;
    unsigned char *probe = read_sysfs_edid(dpy, output, &len);
    if (!probe) return props;                 // no sysfs EDID for this output
    free(probe);

    Atom *out = malloc(sizeof(Atom) * (*nprop + 1));
    if (!out) return props;
    if (props && *nprop) memcpy(out, props, sizeof(Atom) * *nprop);
    out[*nprop] = edid;
    *nprop += 1;
    if (props) XFree(props);
    return out;
}

// Does the X server itself (XWayland) list EDID for this output?
static int server_has_edid(Display *dpy, RROutput output) {
    static Atom *(*real_list)(Display *, RROutput, int *) = NULL;
    if (!real_list) real_list = dlsym(RTLD_NEXT, "XRRListOutputProperties");
    int n = 0;
    Atom *props = real_list(dpy, output, &n);
    Atom edid = XInternAtom(dpy, "EDID", False);
    int found = 0;
    for (int i = 0; props && i < n; i++)
        if (props[i] == edid) { found = 1; break; }
    if (props) XFree(props);
    return found;
}

// Describe EDID as an immutable, non-range property instead of letting
// XWayland answer BadName (which kills the client via the default handler).
XRRPropertyInfo *XRRQueryOutputProperty(Display *dpy, RROutput output, Atom property) {
    static XRRPropertyInfo *(*real)(Display *, RROutput, Atom) = NULL;
    if (!real) real = dlsym(RTLD_NEXT, "XRRQueryOutputProperty");

    if (is_edid_atom(dpy, property) && !server_has_edid(dpy, output)) {
        XRRPropertyInfo *info = calloc(1, sizeof(XRRPropertyInfo));
        if (info) {
            info->pending = False;
            info->range = False;
            info->immutable = True;
            info->num_values = 0;
            info->values = NULL;
        }
        return info;
    }
    return real(dpy, output, property);
}

int XRRGetOutputProperty(Display *dpy, RROutput output, Atom property,
                         long offset, long length, Bool _delete, Bool pending,
                         Atom req_type, Atom *actual_type, int *actual_format,
                         unsigned long *nitems, unsigned long *bytes_after,
                         unsigned char **prop) {
    static int (*real)(Display *, RROutput, Atom, long, long, Bool, Bool, Atom,
                       Atom *, int *, unsigned long *, unsigned long *,
                       unsigned char **) = NULL;
    if (!real) real = dlsym(RTLD_NEXT, "XRRGetOutputProperty");

    int r = real(dpy, output, property, offset, length, _delete, pending, req_type,
                 actual_type, actual_format, nitems, bytes_after, prop);

    if (!is_edid_atom(dpy, property)) return r;
    if (r == Success && *nitems > 0) return r;   // server actually had an EDID

    size_t len = 0;
    unsigned char *edid = read_sysfs_edid(dpy, output, &len);
    if (!edid) return r;

    if (r == Success && *prop) XFree(*prop);
    *actual_type = XA_INTEGER;
    *actual_format = 8;
    *nitems = len;
    *bytes_after = 0;
    *prop = edid;
    return Success;
}
