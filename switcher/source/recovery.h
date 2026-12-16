#pragma once
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#define UI_PATH "sdmc:/config/onyxshell/onyxshell.nro"

static bool recoveryComplete(void) {
    for (int i=0;i<HOMESW_N;++i) if (!homeswExists(homeswParts[i])) return false;
    return homeswExists(UI_PATH);
}

static bool ensureDir(const char *path) {
    return mkdir(path,0777)==0 || errno==EEXIST;
}

// Publish only a complete, read-back verified file. Leave existing overrides
// alone and prefer a previously disabled component to the bundled fallback.
static bool recoverPart(const char *target, const char *source, bool allowOff) {
    if (homeswExists(target)) return true;
    if (errno!=ENOENT) return false;
    char temp[192];
    if (allowOff) {
        snprintf(temp,sizeof(temp),"%s.off",target);
        if (homeswExists(temp)) return rename(temp,target)==0;
        if (errno!=ENOENT) return false;
    }
    snprintf(temp,sizeof(temp),"%s",target);
    *strrchr(temp,'/')=0;
    if (!ensureDir(temp)) return false;
    snprintf(temp,sizeof(temp),"%s.onyx-tmp",target);
    FILE *in=fopen(source,"rb");
    if (!in) return false;
    FILE *out=fopen(temp,"wb");
    if (!out) { fclose(in); return false; }
    static unsigned char buf[65536];
    unsigned char digest[2][32];
    bool ok=true;
    for (int pass=0;pass<2;++pass) {
        Sha256Context hash;
        sha256ContextCreate(&hash);
        size_t n,total=0;
        while ((n=fread(buf,1,sizeof(buf),in))) {
            if (!pass && fwrite(buf,1,n,out)!=n) { ok=false; break; }
            sha256ContextUpdate(&hash,buf,n);
            total+=n;
        }
        sha256ContextGetHash(&hash,digest[pass]);
        if (!total || ferror(in)) ok=false;
        fclose(in);
        if (!pass) {
            if (fclose(out)) ok=false;
            if (!ok || !(in=fopen(temp,"rb"))) { remove(temp); return false; }
        }
    }
    if (!ok || memcmp(digest[0],digest[1],32) || rename(temp,target)) {
        remove(temp); return false;
    }
    return true;
}

static bool recoverShell(void) {
    // Activate HOME last, after its UI, loader and overlay are in place.
    return ensureDir("sdmc:/atmosphere") && ensureDir("sdmc:/atmosphere/contents") &&
        ensureDir("sdmc:/config") && ensureDir("sdmc:/config/onyxshell") &&
        recoverPart(UI_PATH,"romfs:/onyxshell.nro",false) &&
        recoverPart(homeswParts[2],"romfs:/onyxloader.nsp",true) &&
        recoverPart(homeswParts[1],"romfs:/onyxoverlay.nsp",true) &&
        recoverPart(homeswParts[0],"romfs:/onyxcore.nsp",true) && recoveryComplete();
}
