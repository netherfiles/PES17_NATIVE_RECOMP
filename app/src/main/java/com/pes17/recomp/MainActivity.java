package com.pes17.recomp;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

public class MainActivity extends Activity {
    private static final int PICK_EXECUTABLE = 1701;

    public native String getNativeMessage();
    public native String inspectExecutable(String path);

    private TextView status;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(32, 32, 32, 32);

        status = new TextView(this);
        status.setTextSize(16);
        status.setText("Iniciando runtime nativo...");
        status.setTextIsSelectable(true);
        layout.addView(status, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        Button selectButton = new Button(this);
        selectButton.setText("Selecionar PES2017.exe");
        selectButton.setOnClickListener(v -> selectExecutable());
        layout.addView(selectButton, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(this);
        scroll.addView(layout);
        setContentView(scroll);

        try {
            System.loadLibrary("pes17");
            status.setText("Biblioteca nativa carregada.\n" + getNativeMessage()
                    + "\n\nSelecione o PES2017.exe para validar o executável.");
        } catch (Throwable t) {
            status.setText("Falha ao carregar libpes17.so:\n" + t.getMessage());
            Log.e("PES17", "Falha ao carregar runtime", t);
        }
    }

    private void selectExecutable() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, PICK_EXECUTABLE);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PICK_EXECUTABLE || resultCode != RESULT_OK
                || data == null || data.getData() == null) {
            return;
        }

        status.setText("Copiando executável para a área privada do app...");
        new Thread(() -> {
            try {
                Uri uri = data.getData();
                File target = new File(getCacheDir(), "PES2017-selected.exe");
                try (InputStream input = getContentResolver().openInputStream(uri);
                     FileOutputStream output = new FileOutputStream(target)) {
                    if (input == null) {
                        throw new IllegalStateException("Não foi possível abrir o arquivo selecionado.");
                    }
                    byte[] buffer = new byte[1024 * 1024];
                    int read;
                    while ((read = input.read(buffer)) != -1) {
                        output.write(buffer, 0, read);
                    }
                    output.flush();
                }

                String report = inspectExecutable(target.getAbsolutePath());
                runOnUiThread(() -> status.setText(report));
            } catch (Exception e) {
                Log.e("PES17", "Falha ao inspecionar executável", e);
                runOnUiThread(() -> status.setText(
                        "Erro ao analisar o arquivo:\n" + e.getMessage()));
            }
        }).start();
    }
}
