for f in vc4_icd.h vc4_icd_core.c vc4_icd_wsi.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c; do
    mv "$f.txt" "$f"
done

gcc -shared -fPIC -O2 -Wall -Wextra \
    vc4_icd_core.c vc4_icd_wsi.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c \
    -I. -o libvulkan_vc4.so

VK_ICD_FILENAMES=$PWD/vc4_vk_icd.json vulkaninfo --summary

Add -DVK_USE_PLATFORM_XCB_KHR to your compiler flags and -lxcb to your linker flags.

bash
# Example compile command update:
gcc -shared -fPIC -O2 \
    -DVK_USE_PLATFORM_XCB_KHR \
    vc4_icd_core.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c vc4_icd_wsi.c \
    -o libvulkan_vc4.so \
    -ldrm -lxcb -ldl -lpthread
