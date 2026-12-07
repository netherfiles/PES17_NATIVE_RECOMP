package com.pes17.recomp;
import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

public class MainActivity extends Activity {
    private static final int PICK_EXE = 1701;
    private static final int PICK_BAT = 1702;
    private TextView output;
    private Button analyzeButton;
    private Uri selectedExe;
    private Uri selectedBat;
    public native String getNativeMessage();
    public native String analyzeExecutable(String executablePath, String outputDirectory);
    public native boolean initRuntime();
    public native String runRecompiledSmokeTest();
    public native String loadPeExecutable(String executablePath);
    public native String prepareBatWorkingDirectory(String batPath);
    public native boolean findRecompiledFunction(int address);
    public native boolean dispatchCall(int target);
    public native int getEax();
    public native int getEsp();
    static { System.loadLibrary("pes17"); }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(32, 36, 32, 24);
        root.setBackgroundColor(0xFF101820);
        TextView title = new TextView(this);
        title.setText("PES 2017\nNATIVE RECOMPILER");
        title.setTextColor(0xFFFFFFFF); title.setTextSize(24); title.setGravity(Gravity.CENTER);
        root.addView(title);
        TextView subtitle = new TextView(this);
        subtitle.setText("Recompilador estático próprio • x86-32 → IR → C++");
        subtitle.setTextColor(0xFFB7C7D6); subtitle.setTextSize(13); subtitle.setPadding(0, 12, 0, 24);
        root.addView(subtitle);
        Button choose = new Button(this); choose.setText("Selecionar PES2017.exe"); root.addView(choose);
        choose.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE); i.setType("*/*"); startActivityForResult(i, PICK_EXE);
        });
        Button chooseBat = new Button(this); chooseBat.setText("Selecionar BAT do PES 2017"); root.addView(chooseBat);
        chooseBat.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE); i.setType("*/*"); startActivityForResult(i, PICK_BAT);
        });
        analyzeButton = new Button(this); analyzeButton.setText("Analisar e recompilar funções");
        analyzeButton.setEnabled(false); root.addView(analyzeButton);
        analyzeButton.setOnClickListener(v -> runAnalysis());
        Button smokeButton = new Button(this); smokeButton.setText("Executar smoke test da funcao recompilada 0x033743bc"); root.addView(smokeButton);
        smokeButton.setOnClickListener(v -> runSmokeTest());
        Button loadPeButton = new Button(this); loadPeButton.setText("Carregar PE (loader)"); root.addView(loadPeButton);
        loadPeButton.setOnClickListener(v -> runLoadPe());
        Button batButton = new Button(this); batButton.setText("Preparar diretório BAT (PES 2017)"); root.addView(batButton);
        batButton.setOnClickListener(v -> runPrepareBat());
        output = new TextView(this); output.setTextColor(0xFFE5EDF5); output.setTextSize(13);
        output.setTextIsSelectable(true); output.setPadding(0, 24, 0, 24);
        boolean runtimeOk = initRuntime();
        output.setText("Runtime: " + getNativeMessage() + "\nInicializacao do runtime Android: " + (runtimeOk ? "OK" : "FALHOU") + "\nSelecione o executável original do PES 2017.");
        ScrollView scroll = new ScrollView(this); scroll.addView(output);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f)); setContentView(root);
    }
    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == PICK_EXE && resultCode == RESULT_OK && data != null) {
            selectedExe = data.getData(); analyzeButton.setEnabled(selectedExe != null);
            output.setText("Executável selecionado:\n" + selectedExe + "\nToque em Analisar.");
        }
        if (requestCode == PICK_BAT && resultCode == RESULT_OK && data != null) {
            selectedBat = data.getData();
            output.setText("BAT selecionado:\n" + selectedBat + "\nToque em Preparar diretório BAT.");
        }
    }
    private void runAnalysis() {
        analyzeButton.setEnabled(false); output.setText("Copiando executável para armazenamento privado...");
        new Thread(() -> {
            try {
                File input = new File(getCacheDir(), "PES2017.exe");
                try (InputStream in = getContentResolver().openInputStream(selectedExe);
                     FileOutputStream out = new FileOutputStream(input)) {
                    if (in == null) throw new IllegalStateException("Não foi possível abrir o arquivo.");
                    byte[] buffer = new byte[1024 * 1024]; int n;
                    while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                }
                File destination = new File(getFilesDir(), "native-recomp");
                runOnUiThread(() -> output.setText("Executável copiado.\nAnalisando as funções alcançáveis a partir do entry point e dos exports e gerando os fontes C++...\nIsso pode levar alguns minutos e ocupar ~170 MB em armazenamento privado."));
                String result = analyzeExecutable(input.getAbsolutePath(), destination.getAbsolutePath());
                runOnUiThread(() -> output.setText(result));
            } catch (Throwable e) {
                Log.e("PES17", "Falha na análise", e);
                runOnUiThread(() -> output.setText("ERRO: " + e.getMessage()));
            } finally { runOnUiThread(() -> analyzeButton.setEnabled(selectedExe != null)); }
        }).start();
    }
    private void runSmokeTest() {
        new Thread(() -> {
            try {
                String result = runRecompiledSmokeTest();
                runOnUiThread(() -> output.setText(result));
            } catch (Throwable e) {
                Log.e("PES17", "Falha no smoke test", e);
                runOnUiThread(() -> output.setText("ERRO: " + e.getMessage()));
            }
        }).start();
    }
    private void runLoadPe() {
        if (selectedExe == null) { output.setText("Selecione o executável primeiro."); return; }
        new Thread(() -> {
            try {
                File input = new File(getCacheDir(), "PES2017.exe");
                if (!input.exists()) {
                    try (InputStream in = getContentResolver().openInputStream(selectedExe);
                         FileOutputStream out = new FileOutputStream(input)) {
                        if (in == null) throw new IllegalStateException("Não foi possível abrir o arquivo.");
                        byte[] buffer = new byte[1024 * 1024]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                }
                String result = loadPeExecutable(input.getAbsolutePath());
                runOnUiThread(() -> output.setText(result));
            } catch (Throwable e) {
                Log.e("PES17", "Falha no loader PE", e);
                runOnUiThread(() -> output.setText("ERRO: " + e.getMessage()));
            }
        }).start();
    }
    private void runPrepareBat() {
        if (selectedBat == null) { output.setText("Selecione o arquivo BAT primeiro."); return; }
        new Thread(() -> {
            try {
                File input = new File(getCacheDir(), "PES2017.bat");
                if (!input.exists()) {
                    try (InputStream in = getContentResolver().openInputStream(selectedBat);
                         FileOutputStream out = new FileOutputStream(input)) {
                        if (in == null) throw new IllegalStateException("Não foi possível abrir o arquivo.");
                        byte[] buffer = new byte[1024 * 1024]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                }
                String result = prepareBatWorkingDirectory(input.getAbsolutePath());
                runOnUiThread(() -> output.setText(result));
            } catch (Throwable e) {
                Log.e("PES17", "Falha na preparacao BAT", e);
                runOnUiThread(() -> output.setText("ERRO: " + e.getMessage()));
            }
        }).start();
    }
}
