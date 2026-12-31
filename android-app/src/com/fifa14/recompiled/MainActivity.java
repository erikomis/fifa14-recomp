package com.fifa14.recompiled;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.util.Locale;

public final class MainActivity extends Activity {
    private static final int PICK_ISO_REQUEST = 1;
    private static final int PICK_FOLDER_REQUEST = 2;
    static final String PREFERENCES = "fifa14";
    static final String GAME_MODE = "game_mode";   // "folder" or "iso"
    static final String GAME_PATH = "game_path";   // absolute folder path (mode=folder)
    static final String ISO_URI = "iso_uri";       // content:// URI (mode=iso)
    static final String GAME_NAME = "game_name";

    private static final String[] DEFAULT_CANDIDATES = new String[] {
            "/storage/emulated/0/Download/FIFA 14 LEGENDADO",
            "/storage/emulated/0/FIFA 14 LEGENDADO",
            "/storage/emulated/0/FIFA14"
    };

    private TextView statusText;
    private Button playButton;
    private Button permButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        buildScreen();
        refreshState();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshState();
    }

    private void buildScreen() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(0xFF0A1A3A);

        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setGravity(Gravity.CENTER);
        int padding = dp(28);
        content.setPadding(padding, padding, padding, padding);

        TextView title = new TextView(this);
        title.setText("FIFA 14 Recompilado (Android)");
        title.setTextColor(0xFFF7D117);
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        content.addView(title, matchWidth());

        statusText = new TextView(this);
        statusText.setTextColor(0xFFF0F4FC);
        statusText.setTextSize(15);
        statusText.setGravity(Gravity.CENTER);
        addSpaced(content, statusText, 16);

        playButton = new Button(this);
        playButton.setText("Jogar FIFA 14");
        playButton.setAllCaps(false);
        playButton.setTextSize(18);
        playButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                launchGame();
            }
        });
        addSpaced(content, playButton, 20);

        permButton = new Button(this);
        permButton.setText("Permitir acesso aos arquivos do aparelho");
        permButton.setAllCaps(false);
        permButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                requestStoragePermission();
            }
        });
        addSpaced(content, permButton, 12);

        Button pickFolderBtn = new Button(this);
        pickFolderBtn.setText("Selecionar pasta do jogo (default.xex)");
        pickFolderBtn.setAllCaps(false);
        pickFolderBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                pickFolder();
            }
        });
        addSpaced(content, pickFolderBtn, 12);

        Button pickIsoBtn = new Button(this);
        pickIsoBtn.setText("Selecionar imagem .iso");
        pickIsoBtn.setAllCaps(false);
        pickIsoBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                pickIso();
            }
        });
        addSpaced(content, pickIsoBtn, 10);

        scroll.addView(content);
        setContentView(scroll);
    }

    private void refreshState() {
        boolean hasAllFiles = Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager();
        permButton.setVisibility(hasAllFiles ? View.GONE : View.VISIBLE);

        SharedPreferences prefs = getSharedPreferences(PREFERENCES, MODE_PRIVATE);
        String mode = prefs.getString(GAME_MODE, null);
        String path = prefs.getString(GAME_PATH, null);
        String isoUri = prefs.getString(ISO_URI, null);

        if ("folder".equals(mode) && path != null && new File(path, "default.xex").isFile()) {
            statusText.setText("Pasta RGH encontrada:\n" + path + "\nPronto para iniciar em Vulkan (ARM64).");
            playButton.setEnabled(hasAllFiles);
            return;
        }
        if ("iso".equals(mode) && isoUri != null) {
            statusText.setText("ISO selecionada: " + prefs.getString(GAME_NAME, isoUri));
            playButton.setEnabled(true);
            return;
        }

        // Auto-detect extracted RGH folder on storage
        if (hasAllFiles) {
            for (String candidate : DEFAULT_CANDIDATES) {
                if (new File(candidate, "default.xex").isFile()) {
                    prefs.edit()
                            .putString(GAME_MODE, "folder")
                            .putString(GAME_PATH, candidate)
                            .putString(GAME_NAME, new File(candidate).getName())
                            .apply();
                    statusText.setText("FIFA 14 detectado automaticamente (pasta RGH):\n"
                            + candidate + "\nPronto para jogar!");
                    playButton.setEnabled(true);
                    return;
                }
            }
            statusText.setText("Nenhuma pasta do FIFA 14 (default.xex) ou .iso selecionada.");
        } else {
            statusText.setText("Conceda acesso aos arquivos para ler a pasta extraída do FIFA 14 "
                    + "ou selecione uma imagem .iso.");
        }
        playButton.setEnabled(false);
    }

    private void requestStoragePermission() {
        if (Build.VERSION.SDK_INT >= 30) {
            Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName()));
            startActivity(intent);
        }
    }

    private void pickFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        startActivityForResult(intent, PICK_FOLDER_REQUEST);
    }

    private void pickIso() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, PICK_ISO_REQUEST);
    }

    private void launchGame() {
        startActivity(new Intent(this, GameActivity.class));
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();

        if (requestCode == PICK_FOLDER_REQUEST) {
            String docId = DocumentsContract.getTreeDocumentId(uri);
            String resolved = resolvePrimaryPath(docId);
            if (resolved != null && new File(resolved, "default.xex").isFile()) {
                getSharedPreferences(PREFERENCES, MODE_PRIVATE).edit()
                        .putString(GAME_MODE, "folder")
                        .putString(GAME_PATH, resolved)
                        .putString(GAME_NAME, new File(resolved).getName())
                        .apply();
                refreshState();
            } else {
                statusText.setText("A pasta selecionada não contém default.xex ("
                        + (resolved != null ? resolved : docId) + ").");
            }
            return;
        }

        if (requestCode == PICK_ISO_REQUEST) {
            try {
                String name = queryDisplayName(uri);
                if (!name.toLowerCase(Locale.ROOT).endsWith(".iso")) {
                    throw new IOException("selecione um arquivo .iso");
                }
                try (ParcelFileDescriptor pfd = getContentResolver().openFileDescriptor(uri, "r")) {
                    if (pfd == null || pfd.getStatSize() == 0) throw new IOException("arquivo vazio");
                }
                int flags = data.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION;
                if (flags != 0) getContentResolver().takePersistableUriPermission(uri, flags);
                getSharedPreferences(PREFERENCES, MODE_PRIVATE).edit()
                        .putString(GAME_MODE, "iso")
                        .putString(ISO_URI, uri.toString())
                        .putString(GAME_NAME, name)
                        .apply();
                refreshState();
            } catch (Exception e) {
                statusText.setText("Erro ao selecionar ISO: " + e.getMessage());
            }
        }
    }

    private static String resolvePrimaryPath(String docId) {
        if (docId == null) return null;
        if (docId.startsWith("primary:")) {
            return "/storage/emulated/0/" + docId.substring("primary:".length());
        }
        return null;
    }

    private String queryDisplayName(Uri uri) throws IOException {
        try (Cursor cursor = getContentResolver().query(
                uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) return cursor.getString(idx);
            }
        }
        throw new IOException("nome inválido");
    }

    private LinearLayout.LayoutParams matchWidth() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private void addSpaced(LinearLayout parent, View child, int topDp) {
        LinearLayout.LayoutParams params = matchWidth();
        params.topMargin = dp(topDp);
        parent.addView(child, params);
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }
}
