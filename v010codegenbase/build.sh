for f in vc4_icd.h vc4_icd_core.c vc4_icd_wsi.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c; do
    mv "$f.txt" "$f"
done

gcc -shared -fPIC -O2 -Wall -Wextra \
    vc4_icd_core.c vc4_icd_wsi.c vc4_icd_mem_res.c vc4_icd_cmd_submit.c \
    -I. -o libvulkan_vc4.so

VK_ICD_FILENAMES=$PWD/vc4_vk_icd.json vulkaninfo --summary
