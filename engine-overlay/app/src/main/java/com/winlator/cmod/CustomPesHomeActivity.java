package com.winlator.cmod;

import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import androidx.documentfile.provider.DocumentFile;

import java.util.Locale;

/**
 * PES 2017's own front door. The WinXclipse runtime remains the engine below it;
 * this activity deliberately owns the game-specific setup and presentation.
 */
public final class CustomPesHomeActivity extends MainActivity {
    private static final int REQUEST_GAME_FOLDER = 0x17A1;
    private static final String PREFS = "pes17_launcher";
    private static final String KEY_GAME_TREE = "game_tree_uri";

    private TextView folderStatus;
    private TextView validationStatus;
    private Button launchButton;
    private Uri selectedTree;

    @Override
    protected boolean useCustomPesHome() {
        return true;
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

        TextView subtitle = text("Um aplicativo próprio para iniciar o PES 2017, com o motor gráfico e de compatibilidade integrado.", 15, 0xFFB7C2D2);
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
        LinearLayout.LayoutParams launchParams = matchWidth();
        launchParams.topMargin = dp(18);
        page.addView(launchButton, launchParams);

        TextView footer = text("PES17 NATIVE RECOMP  •  XCLIPSE ENGINE", 11, 0xFF66758A);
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
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString(KEY_GAME_TREE, tree.toString()).apply();
            refreshSelection();
        } catch (SecurityException error) {
            validationStatus.setText("O Android não concedeu permissão permanente para essa pasta. Selecione novamente.");
            launchButton.setEnabled(false);
        }
    }

    private void refreshSelection() {
        if (folderStatus == null || validationStatus == null || launchButton == null) return;
        if (selectedTree == null) {
            folderStatus.setText("Nenhuma pasta selecionada");
            validationStatus.setText("Selecione a pasta que contém PES2017.exe.");
            launchButton.setEnabled(false);
            return;
        }

        DocumentFile directory = DocumentFile.fromTreeUri(this, selectedTree);
        DocumentFile executable = directory == null ? null : directory.findFile("PES2017.exe");
        boolean valid = directory != null && directory.isDirectory() && executable != null && executable.isFile();
        folderStatus.setText(directory != null ? directory.getName() : "Pasta sem acesso");
        validationStatus.setText(valid
                ? "PES2017.exe encontrado. Pasta selecionada e permissão salva."
                : "Não encontrei PES2017.exe diretamente nesta pasta. Escolha a pasta principal do jogo.");
        // Intentionally disabled until the SAF folder is mapped into the Wine guest filesystem.
        launchButton.setEnabled(false);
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
}
