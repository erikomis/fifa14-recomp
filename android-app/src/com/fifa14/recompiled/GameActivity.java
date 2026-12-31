package com.fifa14.recompiled;

import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.system.ErrnoException;
import android.system.Os;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.RelativeLayout;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    private static ParcelFileDescriptor isoFd;

    private static final String DEFAULT_RGH_PATH =
            "/storage/emulated/0/FIFA14";

    private TouchControlsView touchControls;

    private static native void nativeSetTouchPad(
            int buttons, int lt, int rt, int lx, int ly, int rx, int ry);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        File appDir = getExternalFilesDir(null);
        if (appDir == null) appDir = getFilesDir();
        appDir.mkdirs();
        new File(appDir, "saves").mkdirs();

        String dataRoot = resolveDataRoot();
        writeConfig(new File(appDir, "fifa14.toml"), appDir, dataRoot);

        try {
            Os.setenv("REX_APP_DIR", appDir.getAbsolutePath(), true);
            Os.setenv("REX_GPU_BACKEND", "vulkan", true);
        } catch (ErrnoException e) {
            throw new RuntimeException(e);
        }
        super.onCreate(savedInstanceState);
        applyImmersive();
        attachTouchOverlay();
    }

    private void attachTouchOverlay() {
        if (mLayout == null) return;
        touchControls = new TouchControlsView(this, new TouchControlsView.Listener() {
            @Override
            public void onTouchPadChanged(int buttons, int lt, int rt, int lx, int ly, int rx, int ry) {
                try {
                    nativeSetTouchPad(buttons, lt, rt, lx, ly, rx, ry);
                } catch (UnsatisfiedLinkError ignored) {
                }
            }
        });
        RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
        mLayout.addView(touchControls, params);
        touchControls.bringToFront();
    }

    @Override
    protected void onPause() {
        if (touchControls != null) touchControls.resetInput();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersive();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"c++_shared", "rexruntime", "fifa14"};
    }

    private String resolveDataRoot() {
        SharedPreferences prefs = getSharedPreferences(MainActivity.PREFERENCES, MODE_PRIVATE);
        String mode = prefs.getString(MainActivity.GAME_MODE, "folder");
        if ("iso".equals(mode)) {
            String uriStr = prefs.getString(MainActivity.ISO_URI, null);
            if (uriStr != null) {
                try {
                    isoFd = getContentResolver().openFileDescriptor(Uri.parse(uriStr), "r");
                    if (isoFd != null) return "/proc/self/fd/" + isoFd.getFd();
                } catch (Exception ignored) {
                }
            }
        }
        String folder = prefs.getString(MainActivity.GAME_PATH, DEFAULT_RGH_PATH);
        if (folder != null && new File(folder, "default.xex").isFile()) {
            return folder;
        }
        return DEFAULT_RGH_PATH;
    }

    private void writeConfig(File toml, File appDir, String gameDataRoot) {
        // Tuned for locked 60 FPS across menus, cutscenes, intros, replays, and matches on Adreno.
        Map<String, String> enforced = new LinkedHashMap<>();
        enforced.put("game_data_root", "\"" + gameDataRoot + "\"");
        enforced.put("gpu_plugin", "\"xenos\"");
        enforced.put("log_file", "\"" + new File(appDir, "fifa14.log").getAbsolutePath() + "\"");
        enforced.put("log_level", "\"info\"");
        enforced.put("gpu_allow_invalid_fetch_constants", "true");
        enforced.put("readback_resolve", "\"none\"");
        enforced.put("protect_zero", "false");
        enforced.put("execute_unclipped_draw_vs_on_cpu", "true");
        enforced.put("async_shader_compilation", "false");
        enforced.put("vulkan_submit_on_primary_buffer_end", "false");
        enforced.put("native_2x_msaa", "true");
        enforced.put("depth_float24_convert_in_pixel_shader", "true");
        enforced.put("depth_float24_convert_msaa_mask", "5");
        enforced.put("clear_memory_page_state", "false");
        // Crowd cards (thousands of quads), point sprites and rectangles: expand them without
        // geometry shaders. Adreno geometry shaders are slow, and with the stands on screen
        // (camera near the goal) the GPU took 60-80 ms a frame: 12-16 FPS instead of 60.
        enforced.put("vulkan_force_convert_quad_lists_to_triangle_lists", "true");
        enforced.put("vulkan_force_expand_point_sprites_in_vs", "true");
        enforced.put("vulkan_force_expand_rectangle_lists_in_vs", "true");
        // The game's occlusion queries (stadium floodlight flares, all over the stands seen
        // near the goal) were handled synchronously: each one ended the render pass, submitted
        // and waited for the GPU to go idle - CPU and GPU waiting on each other, 12-18 FPS.
        // Off, the query reports a fixed visible count (query_occlusion_fake_sample_count).
        enforced.put("occlusion_query_enable", "false");
        enforced.put("anisotropic_override", "4");
        // 60 FPS lock: disable incremental guest clock scaling truncation (exact 16.67 ms)
        // and spin the final 1.8 ms before each vblank so Android's timer slack never drifts
        // while keeping CPU temperature lower during long matches.
        enforced.put("clock_no_scaling", "true");
        enforced.put("video_mode_refresh_rate", "60");
        enforced.put("vsync_spin_us", "1800");
        enforced.put("present_interval_cap", "1");
        enforced.put("present_late_tolerance", "100");
        enforced.put("frame_rate_floor", "60");
        enforced.put("frame_rate_cap", "0");
        enforced.put("frame_rate_cutscene", "0");
        enforced.put("user_language", "9");
        enforced.put("show_fps", "true");

        try {
            List<String> lines = toml.exists()
                    ? new ArrayList<>(Files.readAllLines(toml.toPath(), StandardCharsets.UTF_8))
                    : new ArrayList<>();
            for (Map.Entry<String, String> e : enforced.entrySet()) {
                boolean found = false;
                for (int i = 0; i < lines.size(); i++) {
                    String trimmed = lines.get(i).trim();
                    if (trimmed.startsWith(e.getKey() + " ") || trimmed.startsWith(e.getKey() + "=")) {
                        lines.set(i, e.getKey() + " = " + e.getValue());
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    lines.add(e.getKey() + " = " + e.getValue());
                }
            }
            Files.write(toml.toPath(), lines, StandardCharsets.UTF_8);
        } catch (Exception ignored) {
        }
    }

    private void applyImmersive() {
        Window window = getWindow();
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        window.setDecorFitsSystemWindows(false);
        WindowManager.LayoutParams attrs = window.getAttributes();
        attrs.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        window.setAttributes(attrs);
        WindowInsetsController controller = window.getInsetsController();
        if (controller != null) {
            controller.hide(WindowInsets.Type.systemBars());
            controller.setSystemBarsBehavior(
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }
}
