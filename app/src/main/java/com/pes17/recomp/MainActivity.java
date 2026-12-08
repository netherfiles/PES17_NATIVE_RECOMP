package com.pes17.recomp;
import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.widget.Button;
import android.widget.FrameLayout;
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
    public native String attemptEntryPoint(String executablePath);
    public native String prepareBatWorkingDirectory(String batPath);
    public native boolean findRecompiledFunction(int address);
    public native boolean dispatchCall(int target);
    public native int getEax();
    public native int getEsp();
    public native boolean nativeGlesAttach(android.view.Surface surface, int width, int height);
    public native boolean nativeGlesResize(android.view.Surface surface, int width, int height);
    public native void nativeGlesDetach();
    public native String nativeGlesStatus();
    public native int nativeGlesPresents();
    public native boolean nativeGlesSelfTest(int argb);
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
        Button entryButton = new Button(this); entryButton.setText("Auditar loader + executar EntryPoint"); root.addView(entryButton);
        entryButton.setOnClickListener(v -> runEntryPoint());
        Button batButton = new Button(this); batButton.setText("Preparar diretório BAT (PES 2017)"); root.addView(batButton);
        batButton.setOnClickListener(v -> runPrepareBat());
        Button glesButton = new Button(this); glesButton.setText("Testar backend GLES 3.2 (EGL)"); root.addView(glesButton);
        glesButton.setOnClickListener(v -> openGlesDiagnostics());
        output = new TextView(this); output.setTextColor(0xFFE5EDF5); output.setTextSize(13);
        output.setTextIsSelectable(true); output.setPadding(0, 24, 0, 24);
        boolean runtimeOk = initRuntime();
        output.setText("Runtime: " + getNativeMessage() + "\nInicializacao do runtime Android: " + (runtimeOk ? "OK" : "FALHOU") + "\nSelecione o executável original do PES 2017.");
        ScrollView scroll = new ScrollView(this); scroll.addView(output);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f)); setContentView(root);
    }
    /**
     * Diagnostico do backend grafico: cria uma SurfaceView, liga o contexto EGL
     * (nativeGlesAttach), mostra o status real do driver e permite limpar +
     * apresentar um frame de cor solida. Esse frame e diagnostico, NAO e
     * conteudo do PES.
     */
    private void openGlesDiagnostics() {
        final FrameLayout frame = new FrameLayout(this);
        final SurfaceView view = new SurfaceView(this);
        frame.addView(view, new FrameLayout.LayoutParams(-1, -1));
        final TextView status = new TextView(this);
        status.setTextColor(0xFFFFFFFF);
        status.setTextSize(11);
        status.setBackgroundColor(0xB0000000);
        status.setPadding(24, 12, 24, 12);
        status.setText("GLES: aguardando surface...");
        Button selfTest = new Button(this);
        selfTest.setText("Limpar + apresentar 1 frame (diagnostico)");
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.VERTICAL);
        bar.addView(status);
        bar.addView(selfTest);
        FrameLayout.LayoutParams barParams =
                new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM);
        frame.addView(bar, barParams);
        selfTest.setOnClickListener(v -> {
            boolean ok = nativeGlesSelfTest(0xFF1E3A5F);
            status.setText(nativeGlesStatus() + "\nselfTest=" + ok + " presents=" + nativeGlesPresents());
        });
        view.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                int w = view.getWidth() > 0 ? view.getWidth() : 1280;
                int h = view.getHeight() > 0 ? view.getHeight() : 720;
                boolean ok = nativeGlesAttach(holder.getSurface(), w, h);
                status.setText(nativeGlesStatus() + "\nattach=" + ok);
            }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int w, int h) {
                boolean ok = nativeGlesResize(holder.getSurface(), w, h);
                status.setText(nativeGlesStatus() + "\nresize=" + ok);
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                nativeGlesDetach();
            }
        });
        setContentView(frame);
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
    private void runEntryPoint() {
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
                String result = attemptEntryPoint(input.getAbsolutePath());
                runOnUiThread(() -> output.setText(result));
            } catch (Throwable e) {
                Log.e("PES17", "Falha na tentativa do EntryPoint", e);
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
