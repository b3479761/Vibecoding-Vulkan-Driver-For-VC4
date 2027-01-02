for f in vc4_icd.h vc4_icd_core.c vc4_icd_wsi.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c; do
    mv "$f.txt" "$f"
done

# 1. Download all required dev headers and runtime shared libraries
apt download libvulkan-dev libdrm-dev libdrm2 libxcb1-dev libxcb1

# 2. Extract all packages into the current directory (creates ./usr)
for pkg in *.deb; do
    dpkg-deb -x "$pkg" .
done

# 3. Fix absolute symlinks in ./usr/lib so they resolve locally instead of on the host OS
find ./usr/lib -type l | while read link; do
    target=$(readlink "$link")
    if [[ "$target" == /* ]]; then
        ln -sf "$(pwd)${target}" "$link"
    fi
done

# 4. Compile pointing headers (-I) and libraries (-L) to the local arm64 directories
gcc -shared -fPIC -O2 \
    -DVK_USE_PLATFORM_XCB_KHR \
    vc4_icd_core.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c vc4_icd_wsi.c \
    -I./usr/include -I./usr/include/libdrm \
    -L./usr/lib/aarch64-linux-gnu -L./lib/aarch64-linux-gnu \
    -Wl,-rpath-link,./usr/lib/aarch64-linux-gnu:./lib/aarch64-linux-gnu \
    -o libvulkan_vc4.so \
    -ldrm -lxcb -ldl -lpthread

