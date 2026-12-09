#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/utsname.h>
#include <sys/statvfs.h>
#if defined(__linux__)
#include <sys/sysinfo.h>
#else
#include <strings.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <time.h>
#if defined(__FreeBSD__)
#include <sys/user.h>
#elif defined(__DragonFly__) || defined(__OpenBSD__)
#include <sys/proc.h>
#endif
#endif
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/uio.h>

#define LOGO_LINUX \
"    .--.\n"        \
"   |o_o |\n"       \
"   |:_/ |\n"       \
"  //   \\ \\\n"    \
" (|     | )\n"     \
"/'\\_   _/`\\\n"  \
"\\___)=(___/\n"

#define LOGO_BSD \
"/\\,-'''''-,/\\\n" \
"\\_)       (_/\n"  \
"|           |\n"   \
"|           |\n"   \
" ;         ;\n"    \
"  '-_____-'\n"

#define LOGO_MAC \
"     .:'\n"       \
"    _/ \\_\n"     \
"   /     \\\n"    \
"  /  ___  \\\n"   \
" (__/   \\__)\n"

static const char *logo(void)
{
    struct utsname u;
    if (uname(&u)) return LOGO_LINUX;
    if (!strcasecmp(u.sysname, "Darwin"))  return LOGO_MAC;
    if (!strcasecmp(u.sysname, "FreeBSD") ||
        !strcasecmp(u.sysname, "OpenBSD") ||
        !strcasecmp(u.sysname, "NetBSD") ||
        !strcasecmp(u.sysname, "DragonFly"))  return LOGO_BSD;
    return LOGO_LINUX;
}

static char *map_file(const char *path, size_t *size)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;

    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return NULL;
    }

    char *data = mmap(NULL, (size_t)st.st_size,
                      PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED) return NULL;

    *size = (size_t)st.st_size;
    return data;
}

static void unmap_file(char *data, size_t size)
{
    if (data) munmap(data, size);
}

#if !defined(__linux__)
static long long sysctl_ll(const char *name)
{
    long long v = 0;
    size_t len = sizeof v;
    if (sysctlbyname(name, &v, &len, NULL, 0) != 0) return 0;
    return v;
}
#endif

static long get_uptime(void)
{
#if defined(__linux__)
    struct sysinfo si;
    sysinfo(&si);
    return si.uptime;
#else
    struct timeval tv;
    size_t len = sizeof tv;
    int mib[2] = { CTL_KERN, KERN_BOOTTIME };
    if (sysctl(mib, 2, &tv, &len, NULL, 0) != 0 || !len) return 0;
    return (long)(time(NULL) - tv.tv_sec);
#endif
}

static const char *find_value(const char *data, size_t size, const char *key)
{
    size_t klen = strlen(key);
    const char *p = data;
    const char *end = data + size;

    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t linelen = nl ? (size_t)(nl - p) : (size_t)(end - p);

        if (linelen > klen && !memcmp(p, key, klen) && (p[klen] == ':' || p[klen] == '=')) {
            const char *v = p + klen + 1;
            const char *le = nl ? nl : end;
            while (v < le && (*v == ' ' || *v == '\t')) v++;
            return v;
        }
        if (!nl) break;
        p = nl + 1;
    }
    return NULL;
}

static void copy_value(const char *val, const char *data, size_t size,
                       char *buf, size_t n)
{
    if (!val) { buf[0] = 0; return; }
    const char *end = data + size;
    const char *nl = memchr(val, '\n', (size_t)(end - val));
    size_t len = nl ? (size_t)(nl - val) : (size_t)(end - val);

    if (len >= 1 && *val == '"') { val++; len--; }
    if (len >= 1 && val[len-1] == '"') len--;
    if (len >= n) len = n - 1;

    memcpy(buf, val, len);
    buf[len] = 0;
}

struct memvals {
    long mem_total, mem_avail, mem_free;
    long swap_total, swap_free;
};

static void read_meminfo(struct memvals *m)
{
    memset(m, 0, sizeof *m);
    size_t size;
    char *data = map_file("/proc/meminfo", &size);
    if (!data) {
#if !defined(__linux__)
        long long total;
#if defined(__OpenBSD__)
        total = sysctl_ll("hw.physmem64");
        if (!total) total = sysctl_ll("hw.physmem") * getpagesize();
#else
        total = sysctl_ll("hw.physmem");
#endif
        long long used = sysctl_ll("hw.usermem");
        m->mem_total = (long)(total / 1024);
        m->mem_avail = (long)((total - used) / 1024);
        m->swap_total = (long)(sysctl_ll("vm.swap_total") / 1024);
        m->swap_free = m->swap_total;
#endif
        return;
    }

    static const struct { const char *key; size_t off; } keys[] = {
        { "MemTotal",     offsetof(struct memvals, mem_total)  },
        { "MemAvailable", offsetof(struct memvals, mem_avail)  },
        { "MemFree",      offsetof(struct memvals, mem_free)   },
        { "SwapTotal",    offsetof(struct memvals, swap_total) },
        { "SwapFree",     offsetof(struct memvals, swap_free)  },
    };

    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        const char *v = find_value(data, size, keys[i].key);
        if (v) {
            long val = 0;
            while (*v >= '0' && *v <= '9') { val = val*10 + (*v - '0'); v++; }
            *(long *)((char *)m + keys[i].off) = val;
        }
    }
    unmap_file(data, size);
}

static void get_cpu(char *buf, size_t n)
{
    size_t size;
    char *data = map_file("/proc/cpuinfo", &size);
    if (!data) {
#if !defined(__linux__)
        size_t len = n - 1;
        buf[0] = 0;
        if (sysctlbyname("hw.model", buf, &len, NULL, 0) != 0 || !buf[0]) {
            len = n - 1;
            if (sysctlbyname("machdep.cpu_brand", buf, &len, NULL, 0) != 0)
                buf[0] = 0;
        }
        if (buf[0]) return;
#endif
        snprintf(buf, n, "unknown");
        return;
    }

    const char *v = find_value(data, size, "model name");
    if (!v) v = find_value(data, size, "Hardware");
    if (v) {
        const char *end = data + size;
        const char *nl = memchr(v, '\n', (size_t)(end - v));
        size_t len = nl ? (size_t)(nl - v) : (size_t)(end - v);
        if (len >= n) len = n - 1;
        memcpy(buf, v, len);
        buf[len] = 0;
    } else {
        snprintf(buf, n, "unknown");
    }
    unmap_file(data, size);
}

static void get_distro(char *buf, size_t n)
{
    size_t size;
    char *data = map_file("/etc/os-release", &size);
    if (!data) {
        struct utsname u;
        if (uname(&u) == 0) snprintf(buf, n, "%s %s", u.sysname, u.release);
        else snprintf(buf, n, "Linux");
        return;
    }

    const char *v = find_value(data, size, "PRETTY_NAME");
    if (v) copy_value(v, data, size, buf, n);
    else   snprintf(buf, n, "Linux");

    unmap_file(data, size);
}

static void get_shell(char *buf, size_t n)
{
    const char *sh = getenv("SHELL");
    const char *base = sh ? strrchr(sh, '/') : NULL;
    snprintf(buf, n, "%s", base ? base + 1 : (sh ? sh : "sh"));
}

static void get_wm(char *buf, size_t n)
{
    const char *de = getenv("XDG_CURRENT_DESKTOP");
    if (!de) de = getenv("DESKTOP_SESSION");
    if (!de) de = getenv("XDG_SESSION_TYPE");
    snprintf(buf, n, "%s", de ? de : "n/a");
}

static void get_terminal(char *buf, size_t n)
{
    const char *t = getenv("TERM_PROGRAM");
    if (!t) t = getenv("TERM");
    snprintf(buf, n, "%s", t ? t : "n/a");
}

static void get_resolution(char *buf, size_t n)
{
    DIR *d = opendir("/sys/class/drm");
    if (!d) { snprintf(buf, n, "n/a"); return; }

    struct dirent *e;
    buf[0] = 0;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "card", 4) != 0) continue;
        if (!strchr(e->d_name, '-')) continue;

        char path[256];
        snprintf(path, sizeof path, "/sys/class/drm/%s/modes", e->d_name);
        size_t size;
        char *data = map_file(path, &size);
        if (!data) continue;

        const char *nl = memchr(data, '\n', size);
        size_t len = nl ? (size_t)(nl - data) : size;
        if (len >= n) len = n - 1;
        memcpy(buf, data, len);
        buf[len] = 0;
        unmap_file(data, size);
        if (buf[0]) break;
    }
    closedir(d);
    if (!buf[0]) snprintf(buf, n, "n/a");
}

static void get_disk(char *buf, size_t n)
{
    struct statvfs st;
    if (statvfs("/", &st)) { snprintf(buf, n, "n/a"); return; }
    unsigned long total = (unsigned long)st.f_blocks * st.f_frsize / (1024UL*1024*1024);
    unsigned long avail = (unsigned long)st.f_bavail * st.f_frsize / (1024UL*1024*1024);
    snprintf(buf, n, "%luG / %luG", total - avail, total);
}

static void get_packages(char *buf, size_t n)
{
    size_t size;
    char *data = map_file("/var/lib/dpkg/status", &size);
    if (data) {
        static const char needle[] = "Status: install ok installed";
        const size_t nlen = sizeof needle - 1;

        int count = 0;
        const char *p = data;
        const char *end = data + size;

        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            size_t linelen = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (linelen >= nlen && !memcmp(p, needle, nlen))
                count++;
            if (!nl) break;
            p = nl + 1;
        }
        unmap_file(data, size);
        snprintf(buf, n, "%d (dpkg)", count);
        return;
    }

    DIR *d = opendir("/var/lib/pacman/local");
    if (d) {
        int count = 0;
        struct dirent *e;
        while ((e = readdir(d)))
            if (e->d_name[0] != '.') count++;
        closedir(d);
        snprintf(buf, n, "%d (pacman)", count);
        return;
    }
#if defined(__OpenBSD__) || defined(__NetBSD__)
    d = opendir("/var/db/pkg");
    if (d) {
        int count = 0;
        struct dirent *e;
        struct stat st;
        char path[512];
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            snprintf(path, sizeof path, "/var/db/pkg/%s", e->d_name);
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) count++;
        }
        closedir(d);
        snprintf(buf, n, "%d (pkg)", count);
        return;
    }
#endif
    snprintf(buf, n, "n/a");
}

static int count_processes(void)
{
#if defined(__FreeBSD__) || defined(__DragonFly__) || defined(__OpenBSD__)
    size_t len = 0;
    if (sysctlbyname("kern.proc.all", NULL, &len, NULL, 0) == 0 && len) {
        char *p = malloc(len);
        if (!p) return 0;
        if (sysctlbyname("kern.proc.all", p, &len, NULL, 0) == 0) {
            struct kinfo_proc *kp = (struct kinfo_proc *)p;
            int n = (int)(len / sizeof(*kp));
            int c = 0;
            for (int i = 0; i < n; i++)
                if (i == 0 || kp[i].ki_pid != kp[i-1].ki_pid) c++;
            free(p);
            return c;
        }
        free(p);
        return 0;
    }
    return 0;
#endif
    DIR *d = opendir("/proc");
    if (!d) return 0;
    int c = 0;
    struct dirent *e;
    while ((e = readdir(d)))
        if (e->d_name[0] >= '0' && e->d_name[0] <= '9') c++;
    closedir(d);
    return c;
}

static void render(const char *logo_str, const char *const *body, int nbody)
{
    char logocopy[1024];
    size_t llen = strlen(logo_str);
    if (llen >= sizeof logocopy) llen = sizeof logocopy - 1;
    memcpy(logocopy, logo_str, llen);
    logocopy[llen] = 0;

    char *logo_lines[64];
    int nlogo = 0;
    char *p = logocopy;
    while (*p && nlogo < 64) {
        logo_lines[nlogo++] = p;
        char *nl = strchr(p, '\n');
        if (!nl) break;
        *nl = 0;
        p = nl + 1;
    }

    size_t lw = 0;
    for (int i = 0; i < nlogo; i++) {
        size_t len = strlen(logo_lines[i]);
        if (len > lw) lw = len;
    }
    lw += 2;

    enum { BUFSZ = 8192 };
    char outbuf[BUFSZ];
    size_t o = 0;

    int n = nlogo > nbody ? nlogo : nbody;
    for (int i = 0; i < n; i++) {
        const char *ll = i < nlogo ? logo_lines[i] : "";
        size_t ll_len = strlen(ll);
        const char *bl = i < nbody ? body[i] : "";
        size_t bl_len = strlen(bl);

        if (o + ll_len + 1 < BUFSZ) { memcpy(outbuf + o, ll, ll_len); o += ll_len; }

        if (bl_len) {
            size_t pad = lw - ll_len;
            if (o + pad < BUFSZ) { memset(outbuf + o, ' ', pad); o += pad; }
            if (o + bl_len + 1 < BUFSZ) { memcpy(outbuf + o, bl, bl_len); o += bl_len; }
        }

        if (o < BUFSZ) outbuf[o++] = '\n';
    }

    ssize_t w = write(STDOUT_FILENO, outbuf, o);
    (void)w;
}

int main(void)
{
    struct utsname u;
    uname(&u);

    char host[64], user[64], distro[128], kernel[128], uptime[64];
    char cpu[128], shell[64], wm[64], term[64], res[64], disk[64], pkgs[64];
    char mem[64], swap[64];

    gethostname(host, sizeof host);
    const char *ut = getenv("USER");
    if (!ut) ut = getenv("LOGNAME");
    if (!ut) ut = "user";
    snprintf(user, sizeof user, "%s@%s", ut, host);

    get_distro(distro, sizeof distro);
    snprintf(kernel, sizeof kernel, "%s %s", u.sysname, u.release);

    long up = get_uptime();
    snprintf(uptime, sizeof uptime, "%ldd %ldh %ldm",
             up/86400, (up%86400)/3600, (up%3600)/60);

    get_cpu(cpu, sizeof cpu);
    get_shell(shell, sizeof shell);
    get_wm(wm, sizeof wm);
    get_terminal(term, sizeof term);
    get_resolution(res, sizeof res);
    get_disk(disk, sizeof disk);
    get_packages(pkgs, sizeof pkgs);

    struct memvals m;
    read_meminfo(&m);
    long avail = m.mem_avail ? m.mem_avail : m.mem_free;
    snprintf(mem, sizeof mem, "%ldM / %ldM",
             (m.mem_total - avail) / 1024, m.mem_total / 1024);

    if (m.swap_total > 0)
        snprintf(swap, sizeof swap, "%ldM / %ldM",
                 (m.swap_total - m.swap_free) / 1024, m.swap_total / 1024);
    else
        snprintf(swap, sizeof swap, "none");

    char buf_os[256], buf_kernel[256], buf_uptime[128], buf_shell[128];
    char buf_wm[128], buf_term[128], buf_res[128], buf_cpu[256];
    char buf_mem[128], buf_swap[128], buf_disk[128], buf_pkgs[128], buf_procs[64];

    snprintf(buf_os,     sizeof buf_os,     "os       %s", distro);
    snprintf(buf_kernel, sizeof buf_kernel, "kernel   %s", kernel);
    snprintf(buf_uptime, sizeof buf_uptime, "uptime   %s", uptime);
    snprintf(buf_shell,  sizeof buf_shell,  "shell    %s", shell);
    snprintf(buf_wm,     sizeof buf_wm,     "wm       %s", wm);
    snprintf(buf_term,   sizeof buf_term,   "term     %s", term);
    snprintf(buf_res,    sizeof buf_res,    "res      %s", res);
    snprintf(buf_cpu,    sizeof buf_cpu,    "cpu    %s", cpu);
    snprintf(buf_mem,    sizeof buf_mem,    "mem    %s", mem);
    snprintf(buf_swap,   sizeof buf_swap,   "swap     %s", swap);
    snprintf(buf_disk,   sizeof buf_disk,   "disk     %s", disk);
    snprintf(buf_pkgs,   sizeof buf_pkgs,   "pkgs     %s", pkgs);
    snprintf(buf_procs,  sizeof buf_procs,  "procs    %d", count_processes());

    const char *body[] = {
        user,
        "-----------------",
        buf_os, buf_kernel, buf_uptime,
        buf_shell, buf_wm, buf_term, buf_res,
        buf_cpu, buf_mem, buf_swap, buf_disk, buf_pkgs, buf_procs
    };
    int nbody = sizeof body / sizeof *body;

    render(logo(), body, nbody);
    return 0;
}
