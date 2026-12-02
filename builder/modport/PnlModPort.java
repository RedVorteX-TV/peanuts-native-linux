package dev.peanuts.mods;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Map;
import java.util.Set;

/**
 * Peanuts Native for Linux: a mod port (ModPort, Peanuts Native's own Java, built as it is) run from the launcher's helper (builder/pnl_tool.py import-mod),
 * as the Android app's ModImporter runs it: the port's files of the mod copied, the game's sound banks and files it names, and the game's own archives
 * with the port's texts and pictures in them.
 *
 *   PnlModPort <recipe.tsv> <mod root> <out folder> <game files folder, or ->
 *
 * The game files folder holds the files of the game's RomFS the port reads, at their RomFS paths (pnl_tool.py takes them out of the game's .nup first).
 * Prints "name=<the port's name>" and "files=<n>"; exit 3: the recipe is not this mod's; 1: an error ("error: <text>").
 */
public final class PnlModPort {
    public static void main(String[] a) {
        try {
            if (a.length != 4) throw new IOException("usage: PnlModPort <recipe.tsv> <mod root> <out folder> <game files folder or ->");
            File recipe = new File(a[0]), root = new File(a[1]), out = new File(a[2]);
            ModPort p = ModPort.parse(recipe.getName(), new String(Files.readAllBytes(recipe.toPath()), StandardCharsets.UTF_8));
            if (!p.matches(ModPort.files(root).keySet())) { System.out.println("nomatch"); System.exit(3); }
            File gd = a[3].equals("-") ? null : new File(a[3]);
            ModPort.GameFiles game = gd == null ? null : path -> {
                File f = new File(gd, path);
                return f.isFile() ? Files.readAllBytes(f.toPath()) : null;
            };
            int n = 0;
            for (Map.Entry<String, File> e : p.plan(root).entrySet()) {
                File t = new File(out, e.getKey());
                Files.createDirectories(t.getParentFile().toPath());
                Files.copy(e.getValue().toPath(), t.toPath(), StandardCopyOption.REPLACE_EXISTING);
                n++;
            }
            Set<String> wrote = p.gamefiles(game, out);
            n += wrote.size();
            for (Map.Entry<String, byte[]> e : p.edits(root, game).entrySet()) {
                File t = new File(out, e.getKey());
                Files.createDirectories(t.getParentFile().toPath());
                Files.write(t.toPath(), e.getValue());
                n++;
            }
            System.out.println("name=" + p.name);
            System.out.println("files=" + n);
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            System.out.println("error: " + (e.getMessage() == null ? e.toString() : e.getMessage()));
            System.exit(1);
        }
    }
}
