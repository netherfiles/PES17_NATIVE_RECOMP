package com.winlator.cmod;

import android.app.AlertDialog;
import android.app.ProgressDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.os.StatFs;
import android.util.Log;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import androidx.documentfile.provider.DocumentFile;

import com.winlator.cmod.container.Container;
import com.winlator.cmod.container.ContainerManager;
import com.winlator.cmod.contents.ContentsManager;
import com.winlator.cmod.core.WineInfo;
import com.winlator.cmod.XServerDisplayActivity;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicLong;

/**
 * PES 2017's own front door. WinXclipse supplies the compatibility runtime;
 * this activity owns game selection, import consent and the PES launch flow.
 */
public final class CustomPesHomeActivity extends MainActivity {
    private static final String TAG = "PES17Launcher";
    private static final int REQUEST_GAME_FOLDER = 0x17A1;
    private static final String PREFS = "pes17_launcher";
    private static final String KEY_GAME_TREE = "game_tree_uri";
    private static final String KEY_IMPORTED_TREE = "imported_tree_uri";
    private static final String KEY_CONTAINER_ID = "container_id";
    private static final String GAME_DIR_NAME = "PES2017";

    private final ExecutorService ioExecutor = Executors.newSingleThreadExecutor();
    private TextView folderStatus;
    private TextView validationStatus;
    private Button launchButton;
    private Uri selectedTree;
    private boolean busy;
    private boolean runtimeReady;

    @Override
    protected boolean useCustomPesHome() {
        return true;
    }

    @Override
    protected void onRuntimeReady() {
        super.onRuntimeReady();
        runtimeReady = true;
        if (validationStatus != null) {
            validationStatus.setText("Motor pronto. O ambiente do PES 2017 pode ser preparado.");
            refreshSelection();
        }
    }

    @Override
    protected void onRuntimePreparationFailed(String reason) {
        runtimeReady = false;
        if (launchButton != null) launchButton.setEnabled(false);
        if (validationStatus != null) {
            String detail = reason == null || reason.trim().isEmpty()
                    ? "O instalador não informou o motivo."
                    : reason;
            validationStatus.setText("Falha na preparação inicial do motor: " + detail
                    + " O botão de jogar permanecerá bloqueado. Feche e abra o PES 2017 Native para tentar novamente.");
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        selectedTree = readSavedTree();
        showPesHome();
        refreshSelection();
    }

    private Uri readSavedTree() {
        String value = getSharedPreferences(PREFS, MODE_PRIVATE).getString(KEY_GAME_TREE, null);
        if (value == null || value.isEmpty()) return null;
        try { return Uri.parse(value); }
        catch (RuntimeException ignored) { return null; }
    }

    private SharedPreferences prefs() {
        return getSharedPreferences(PREFS, MODE_PRIVATE);
    }

    private void showPesHome() {
        int pad = dp(22);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER_HORIZONTAL);
        page.setPadding(pad, dp(30), pad, pad);
        page.setBackgroundColor(0xFF090D16);

        TextView eyebrow = text("PES 2017  /  ANDROID", 13, 0xFF8DA8C8);
        eyebrow.setLetterSpacing(0.16f);
        page.addView(eyebrow, matchWrap());

        TextView title = text("SEU JOGO.\nSEU CAMPO.", 34, 0xFFFFFFFF);
        title.setTypeface(android.graphics.Typeface.DEFAULT, android.graphics.Typeface.BOLD);
        title.setGravity(Gravity.CENTER);
        title.setPadding(0, dp(28), 0, dp(12));
        page.addView(title, matchWrap());

        TextView subtitle = text("Seu launcher para iniciar o PES 2017 com um motor de compatibilidade integrado.", 15, 0xFFB7C2D2);
        subtitle.setGravity(Gravity.CENTER);
        page.addView(subtitle, matchWrap());

        TextView section = text("INSTALAÇÃO DO JOGO", 12, 0xFF8DA8C8);
        section.setPadding(0, dp(42), 0, dp(10));
        page.addView(section, matchWrap());

        folderStatus = text("Nenhuma pasta selecionada", 14, 0xFFFFFFFF);
        folderStatus.setPadding(dp(14), dp(16), dp(14), dp(16));
        folderStatus.setBackgroundColor(0xFF172235);
        page.addView(folderStatus, matchWidth());

        Button choose = new Button(this);
        choose.setText("SELECIONAR PASTA DO PES 2017");
        choose.setOnClickListener(v -> chooseGameFolder());
        LinearLayout.LayoutParams chooseParams = matchWidth();
        chooseParams.topMargin = dp(14);
        page.addView(choose, chooseParams);

        validationStatus = text("Selecione a pasta que contém PES2017.exe.", 13, 0xFFB7C2D2);
        validationStatus.setPadding(0, dp(12), 0, dp(8));
        page.addView(validationStatus, matchWrap());

        launchButton = new Button(this);
        launchButton.setText("JOGAR PES 2017");
        launchButton.setEnabled(false);
        launchButton.setOnClickListener(v -> prepareLaunch());
        LinearLayout.LayoutParams launchParams = matchWidth();
        launchParams.topMargin = dp(18);
        page.addView(launchButton, launchParams);

        TextView footer = text("PES 2017 NATIVE  •  ANDROID EDITION", 11, 0xFF66758A);
        footer.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams footerParams = matchWidth();
        footerParams.topMargin = dp(34);
        page.addView(footer, footerParams);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(page);
        setContentView(scroll);
    }

    private void chooseGameFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_GAME_FOLDER);
    }

    @Override
    public void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_GAME_FOLDER || resultCode != RESULT_OK || data == null) return;
        Uri tree = data.getData();
        if (tree == null) return;
        int flags = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        try {
            getContentResolver().takePersistableUriPermission(tree, flags);
            selectedTree = tree;
            prefs().edit().putString(KEY_GAME_TREE, tree.toString()).apply();
            refreshSelection();
        } catch (SecurityException error) {
            validationStatus.setText("O Android não concedeu acesso permanente. Selecione a pasta novamente.");
            launchButton.setEnabled(false);
        }
    }

    private DocumentFile selectedDirectory() {
        return selectedTree == null ? null : DocumentFile.fromTreeUri(this, selectedTree);
    }

    private boolean isValidGameFolder(DocumentFile directory) {
        DocumentFile executable = directory == null ? null : directory.findFile("PES2017.exe");
        return directory != null && directory.isDirectory()
                && executable != null && executable.isFile() && executable.canRead();
    }

    private File importedGameDirectory() {
        return new File(new File(getFilesDir(), "storage"), GAME_DIR_NAME);
    }

    private boolean importedFromCurrentSelection() {
        String importedTree = prefs().getString(KEY_IMPORTED_TREE, null);
        File executable = new File(importedGameDirectory(), "PES2017.exe");
        return selectedTree != null && selectedTree.toString().equals(importedTree)
                && executable.isFile() && executable.canRead();
    }

    private void refreshSelection() {
        if (folderStatus == null || validationStatus == null || launchButton == null) return;
        DocumentFile directory = selectedDirectory();
        if (directory == null) {
            folderStatus.setText("Nenhuma pasta selecionada");
            validationStatus.setText("Selecione a pasta principal que contém PES2017.exe.");
            launchButton.setEnabled(false);
            return;
        }
        boolean valid = isValidGameFolder(directory);
        folderStatus.setText(directory.getName() != null ? directory.getName() : "Pasta selecionada");
        validationStatus.setText(!valid
                ? "Não encontrei PES2017.exe diretamente nesta pasta. Escolha a pasta principal do jogo."
                : !runtimeReady
                    ? "PES2017.exe encontrado. A preparação inicial do motor ainda está em andamento."
                    : importedFromCurrentSelection()
                        ? "PES2017.exe pronto. Arquivos já importados para o ambiente do jogo."
                        : "PES2017.exe encontrado. O jogo será copiado após sua confirmação.");
        launchButton.setEnabled(valid && runtimeReady && !busy);
    }

    private void prepareLaunch() {
        if (busy) return;
        if (!runtimeReady) {
            showError("O motor ainda está preparando os arquivos iniciais. Aguarde a mensagem de motor pronto e tente novamente.");
            return;
        }
        DocumentFile directory = selectedDirectory();
        if (!isValidGameFolder(directory)) {
            refreshSelection();
            return;
        }
        if (importedFromCurrentSelection()) {
            ensureContainerAndLaunch();
            return;
        }

        setBusy(true, "Analisando o tamanho da pasta do jogo...");
        ioExecutor.execute(() -> {
            long size = measureTree(directory);
            runOnUiThread(() -> {
                setBusy(false, "");
                if (isFinishing()) return;
                long free = new StatFs(getFilesDir().getAbsolutePath()).getAvailableBytes();
                long required = size > 0 ? (long) (size * 1.10d) : 0L;
                if (required > 0 && free < required) {
                    showError("Espaço insuficiente. A pasta tem aproximadamente " + formatBytes(size)
                            + ", mas o aplicativo precisa de espaço livre adicional. Libere armazenamento e tente novamente.");
                    return;
                }
                String sizeText = size > 0 ? formatBytes(size) : "não informado pelo Android";
                new AlertDialog.Builder(this)
                        .setTitle("Preparar o PES 2017")
                        .setMessage("O jogo será copiado para o armazenamento privado do PES 2017 Native.\n\n"
                                + "Tamanho estimado: " + sizeText + ".\n\n"
                                + "A pasta original permanecerá intacta. A cópia pode ocupar vários GB. Deseja continuar?")
                        .setNegativeButton("CANCELAR", null)
                        .setPositiveButton("COPIAR E CONTINUAR", (dialog, which) -> importGameFolder(directory, size))
                        .show();
            });
        });
    }

    private long measureTree(DocumentFile node) {
        if (node == null) return 0L;
        if (node.isFile()) return Math.max(0L, node.length());
        long total = 0L;
        DocumentFile[] children = node.listFiles();
        for (DocumentFile child : children) total += measureTree(child);
        return total;
    }

    private void importGameFolder(DocumentFile source, long totalBytes) {
        setBusy(true, "Copiando os arquivos do PES 2017...");
        ProgressDialog progress = new ProgressDialog(this);
        progress.setTitle("Importando PES 2017");
        progress.setMessage("Preparando a cópia...");
        progress.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
        progress.setMax(100);
        progress.setProgress(0);
        progress.setCancelable(false);
        progress.show();

        ioExecutor.execute(() -> {
            File storage = new File(getFilesDir(), "storage");
            File staging = new File(storage, ".pes17-importing");
            File destination = importedGameDirectory();
            AtomicLong copied = new AtomicLong(0L);
            try {
                if (!storage.isDirectory() && !storage.mkdirs()) throw new java.io.IOException("Não foi possível preparar o armazenamento privado.");
                deleteRecursively(staging);
                if (!staging.mkdirs()) throw new java.io.IOException("Não foi possível criar a pasta temporária.");
                copyDocumentTree(source, staging, copied, totalBytes, progress);
                File copiedExe = new File(staging, "PES2017.exe");
                if (!copiedExe.isFile()) throw new java.io.IOException("PES2017.exe não apareceu na cópia.");
                deleteRecursively(destination);
                if (!staging.renameTo(destination)) throw new java.io.IOException("Não foi possível finalizar a cópia do jogo.");
                prefs().edit().putString(KEY_IMPORTED_TREE, selectedTree.toString()).apply();
                runOnUiThread(() -> {
                    progress.dismiss();
                    setBusy(false, "");
                    refreshSelection();
                    validationStatus.setText("Cópia concluída. Preparando o ambiente exclusivo do PES 2017...");
                    ensureContainerAndLaunch();
                });
            } catch (Exception error) {
                Log.e(TAG, "Falha ao importar a pasta do jogo", error);
                deleteRecursively(staging);
                runOnUiThread(() -> {
                    progress.dismiss();
                    setBusy(false, "");
                    showError("Não foi possível copiar o jogo: " + error.getMessage()
                            + "\n\nA pasta original não foi alterada. Confira o espaço livre e a permissão da pasta.");
                });
            }
        });
    }

    private void copyDocumentTree(DocumentFile source, File destination,
                                  AtomicLong copied, long totalBytes, ProgressDialog progress) throws Exception {
        DocumentFile[] children = source.listFiles();
        for (DocumentFile child : children) {
            String name = child.getName();
            if (name == null || name.isEmpty() || name.equals(".") || name.equals("..") || name.contains("/"))
                throw new java.io.IOException("Nome de arquivo inválido na pasta selecionada.");
            File target = new File(destination, name);
            if (child.isDirectory()) {
                if (!target.isDirectory() && !target.mkdirs()) throw new java.io.IOException("Falha ao criar " + name);
                copyDocumentTree(child, target, copied, totalBytes, progress);
            } else if (child.isFile()) {
                try (InputStream input = getContentResolver().openInputStream(child.getUri());
                     OutputStream output = new FileOutputStream(target)) {
                    if (input == null) throw new java.io.IOException("Não foi possível ler " + name);
                    byte[] buffer = new byte[64 * 1024];
                    int count;
                    while ((count = input.read(buffer)) != -1) {
                        output.write(buffer, 0, count);
                        long amount = copied.addAndGet(count);
                        if (totalBytes > 0) {
                            int percent = (int) Math.min(100L, amount * 100L / totalBytes);
                            runOnUiThread(() -> progress.setProgress(percent));
                        }
                    }
                    output.flush();
                }
            }
        }
    }

    private void ensureContainerAndLaunch() {
        if (!runtimeReady) {
            setBusy(false, "Aguarde a preparação inicial do motor antes de criar o ambiente Wine.");
            return;
        }
        setBusy(true, "Preparando o ambiente Wine exclusivo do PES 2017...");
        ContainerManager manager = new ContainerManager(this);
        int savedId = prefs().getInt(KEY_CONTAINER_ID, 0);
        Container existing = savedId > 0 ? manager.getContainerById(savedId) : null;
        if (existing != null) {
            launchWithContainer(existing);
            return;
        }

        try {
            ContentsManager contents = new ContentsManager(this);
            contents.syncContents();
            JSONObject config = new JSONObject();
            config.put("name", "PES 2017");
            config.put("wineVersion", WineInfo.MAIN_WINE_VERSION.identifier());
            config.put("dxwrapperConfig", Container.DEFAULT_DXWRAPPERCONFIG);
            config.put("graphicsDriverConfig", Container.DEFAULT_GRAPHICSDRIVERCONFIG);
            config.put("emulator", Container.DEFAULT_EMULATOR);
            config.put("drives", Container.DEFAULT_DRIVES);
            config.put("exclusiveXInput", false);
            config.put("extraData", new JSONObject().put("rendererFilterMode", "2"));
            manager.createContainerAsync(config, contents, created -> {
                if (created == null) {
                    setBusy(false, "");
                    showError("O motor não conseguiu criar o ambiente Wine. Verifique se a preparação inicial do aplicativo terminou e tente novamente.");
                    return;
                }
                prefs().edit().putInt(KEY_CONTAINER_ID, created.id).apply();
                launchWithContainer(created);
            });
        } catch (Exception error) {
            Log.e(TAG, "Falha ao preparar container", error);
            setBusy(false, "");
            Log.e(TAG, "Falha ao preparar o ambiente Wine", error);
            showError("Falha ao preparar o ambiente: " + error.getClass().getSimpleName()
                    + (error.getMessage() == null ? "" : " — " + error.getMessage()));
        }
    }

    private void launchWithContainer(Container container) {
        try {
            File desktop = container.getDesktopDir();
            if (!desktop.isDirectory() && !desktop.mkdirs()) throw new java.io.IOException("Pasta de atalhos indisponível.");
            File shortcut = new File(desktop, "PES 2017.desktop");
            String desktopEntry = "[Desktop Entry]\n"
                    + "Name=PES 2017\n"
                    + "Exec=wine E:\\\\PES2017\\\\PES2017.exe\n"
                    + "Type=Application\n"
                    + "StartupNotify=false\n";
            try (FileOutputStream output = new FileOutputStream(shortcut, false)) {
                output.write(desktopEntry.getBytes(java.nio.charset.StandardCharsets.UTF_8));
                output.flush();
            }
            Intent intent = new Intent(this, XServerDisplayActivity.class);
            intent.putExtra("container_id", container.id);
            intent.putExtra("shortcut_path", shortcut.getAbsolutePath());
            intent.putExtra("shortcut_name", "PES 2017");
            intent.putExtra("disableXinput", "0");
            setBusy(false, "");
            startActivity(intent);
        } catch (Exception error) {
            Log.e(TAG, "Falha ao iniciar a sessão do jogo", error);
            setBusy(false, "");
            showError("O ambiente foi criado, mas não foi possível preparar o atalho: " + error.getMessage());
        }
    }

    private void setBusy(boolean value, String message) {
        busy = value;
        if (launchButton != null) {
            launchButton.setEnabled(!value && runtimeReady && isValidGameFolder(selectedDirectory()));
            launchButton.setText(value ? "PREPARANDO..." : "JOGAR PES 2017");
        }
        if (validationStatus != null && message != null && !message.isEmpty()) validationStatus.setText(message);
    }

    private void showError(String message) {
        if (isFinishing()) return;
        new AlertDialog.Builder(this)
                .setTitle("PES 2017 Native")
                .setMessage(message)
                .setPositiveButton("OK", null)
                .show();
    }

    private void deleteRecursively(File file) {
        if (file == null || !file.exists()) return;
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) for (File child : children) deleteRecursively(child);
        }
        if (!file.delete()) Log.w(TAG, "Não foi possível remover arquivo temporário: " + file);
    }

    private String formatBytes(long bytes) {
        if (bytes < 1024L) return bytes + " B";
        double value = bytes;
        String[] units = {"KB", "MB", "GB", "TB"};
        int unit = -1;
        do { value /= 1024.0; unit++; } while (value >= 1024.0 && unit < units.length - 1);
        return String.format(Locale.getDefault(), "%.1f %s", value, units[unit]);
    }

    private TextView text(String value, int sp, int color) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(sp);
        view.setTextColor(color);
        return view;
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    private LinearLayout.LayoutParams matchWidth() {
        return matchWrap();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        ioExecutor.shutdown();
    }
}
