# Load the matching Mesa EGL, GLX, GBM and DRI libraries in the Plasma session.
if [ -r /dev/dri/by-path/platform-13000000.gpu-render ] &&
   [ -r /opt/degas-mesa-26.3.1/lib64/gbm/dri_gbm.so ] &&
   [ -r /opt/degas-mesa-26.3.1/lib64/libGLX_mesa.so.0 ]; then
    case ":${LD_LIBRARY_PATH:-}:" in
        *:/opt/degas-mesa-26.3.1/lib64:*) ;;
        *) export LD_LIBRARY_PATH="/opt/degas-mesa-26.3.1/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ;;
    esac
    export GBM_BACKENDS_PATH=/opt/degas-mesa-26.3.1/lib64/gbm
    export LIBGL_DRIVERS_PATH=/opt/degas-mesa-26.3.1/lib64/dri

    if [ -r /opt/degas-mesa-26.3.1/share/vulkan/icd.d/panvk-degas.json ] &&
       [ -r /opt/degas-mesa-26.3.1/lib64/libvulkan_panfrost.so ]; then
        export VK_DRIVER_FILES=/opt/degas-mesa-26.3.1/share/vulkan/icd.d/panvk-degas.json
        export MESA_LOADER_DRIVER_OVERRIDE=zink
        # HACK(degas): Mesa 26.3.1 marks PanVK on Mali-G615 as experimental.
        export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1
    fi
fi
