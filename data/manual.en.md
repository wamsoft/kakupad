---
title: Using kakupad
numbering: false
---

kakupad is a text editor for both program code and Japanese prose. You can write prose while a preview shows it typeset, horizontally or vertically, and write Markdown while seeing it set. Both can be exported to PDF.

Open this help with F1 or the Help button in the top bar; Esc closes it.

## Modes

A document opens in one of three modes. Click the mode name in the status bar (the strip at the bottom) to cycle code → prose → Markdown.

| Mode | Opens | What it does |
|---|---|---|
| Code | anything not below | colours code by language; no wrapping by default |
| Prose | `.txt` | ruby, emphasis dots and other markup; horizontal or vertical preview; PDF export |
| Markdown | `.md` `.markdown` | coloured edit view; a typeset preview (tables, maths, footnotes, diagrams); PDF export |

`CMakeLists.txt` opens in code mode even though it ends in .txt.

### Code colouring

- The language comes from the file extension (C, C++, C#, Java, JavaScript, TypeScript, Go, Python, Rust, Lua, Ruby, Perl, SQL, shell, PowerShell, batch, CMake, Makefile, JSON, YAML, TOML, INI, XML, HTML, CSS and more).
- The language button in the status bar (such as "C++ ▲") lets you pick one by hand.
  - "Auto" uses the language from the file name; "Plain" turns colouring off.
  - The choice is for this document only; opening another file goes back to Auto.
- Large files (over 256 KB) are recoloured once you pause typing. Files over 8 MB are not coloured.

### Prose markup

| Write | Meaning |
|---|---|
| `｜親文字《おやもじ》` | ruby (`｜` marks where the base text starts) |
| `漢字《かんじ》` | ruby (the run of kanji is the base text) |
| `《《強調》》` | emphasis dots |
| `｜《` | a literal `《` |
| `［＃「…」に傍点］` `［＃「…」に傍線］` `［＃太字］…［＃太字終わり］` and so on | Aozora Bunko notes (emphasis dots, sidelines, bold, italic, tate-chu-yoko, ruby) |
| `［＃「…」は大見出し］` (also 中, 小) | make the line a heading |
| `［＃３字下げ］` `［＃ここから２字下げ］`…`［＃ここで字下げ終わり］` | indent |
| `［＃地付き］` `［＃地から３字上げ］` | push the line to its end |
| `［＃改ページ］` | page break (PDF screen) |
| `［＃言語 en］…［＃言語終わり］` | set this part in that language (English here) |

Runs of Latin letters are set as English automatically unless the setting is off. Notes `［＃…］` that are not
understood are left out of the preview. The full rules are jtypeset's "text notation"
(https://wamsoft.github.io/jtypeset/text-notation/).

## Preview

- In prose and Markdown mode, Preview in the top bar (Ctrl+Shift+V) shows the typeset text in the right half.
- In prose mode, Vertical switches between vertical and horizontal writing.
- The preview follows the editor's caret. Clicking the preview moves the caret there, and dragging selects the matching text in the editor (by character in prose, by line in Markdown). Dragging past the edge scrolls the preview.
- Markdown is set again once you pause typing.

## PDF export

1. In prose or Markdown mode, press PDF at the left of the top bar. The editor gives way to the page settings on the left and the pages on the right.
2. Set up the pages on the left; the pages on the right follow at once.
   - Paper (A4, A5, B5, B6, bunko, shinsho), writing direction, font size, margins, columns (1–3), running head (the title), page numbers
   - View: see a whole page, or fit the page width.
3. Save PDF… asks where to write it. Esc or Close goes back to editing.

- The page settings are kept as app settings.
- In Markdown, the document's front matter (the part between `---` lines at the top) comes first.
- The running head is the document's title in Markdown, else the file name; in prose it is the file name.

## Find and replace

- Ctrl+F opens find, Ctrl+H find and replace.
- Enter goes to the next hit, Shift+Enter to the previous one; so do F3 / Shift+F3.
- In the replace field, Enter replaces one and Ctrl+Enter replaces all. Tab switches fields; Esc closes.

## Shortcuts

### Files

| Keys | Action |
|---|---|
| Ctrl+O | open |
| Ctrl+S | save (save as for an untitled document) |
| Ctrl+Shift+S | save as |
| Ctrl+Q | quit (asks about unsaved changes) |

You can also drop a file on the window. The encoding (UTF-8, UTF-16, Shift_JIS) is detected when the file is opened
and shown in the status bar. Saving writes the same encoding, BOM and newline style back. When the text has characters
Shift_JIS cannot hold (emoji, for example), kakupad asks whether to save it as UTF-8 instead.

Press the encoding in the status bar ("Shift_JIS ▲" and so on) to choose another one:

- "Reopen with encoding" reads the file again in that encoding, when the detection guessed wrong and the text is garbled
  (unsaved edits are lost, so kakupad asks first).
- "Save with encoding" writes the document in that encoding from now on; a document with a file is saved at once.

### Editing

| Keys | Action |
|---|---|
| Ctrl+Z / Ctrl+Y (Ctrl+Shift+Z) | undo / redo |
| Ctrl+C / Ctrl+X / Ctrl+V | copy / cut / paste |
| Ctrl+A | select all |
| Ctrl+D | add the next occurrence of the word to the selection |
| Ctrl+L | select the line |
| Ctrl+Shift+K | delete lines |
| Alt+Up / Alt+Down | move lines up / down |
| Ctrl+] / Ctrl+[ | indent / unindent |
| Tab / Shift+Tab | insert a tab (indent when several lines are selected) / unindent |
| Ctrl+Backspace / Ctrl+Delete | delete by word |
| Esc | back to one caret; drop the selection |

### Caret and scrolling

| Keys | Action |
|---|---|
| Ctrl+Left / Ctrl+Right | move by word |
| Home / End | edge of the line (of the visual row when wrapping) |
| Ctrl+Home / Ctrl+End | start / end of the document |
| PageUp / PageDown | move by a screen |
| Ctrl+Up / Ctrl+Down | scroll |
| Ctrl+Shift+Up / Ctrl+Shift+Down | add a caret on the line above / below |
| Shift with a move | extend the selection |

### Screen

| Keys | Action |
|---|---|
| Ctrl+Shift+V | open / close the preview |
| Alt+Z | toggle wrapping (this document only) |
| Ctrl+, | open / close the settings |
| F1 | open / close this help |
| Esc | close the settings, PDF screen, language list or help |

### Mouse

- Click places the caret, drag selects, double-click selects a word, triple-click a line.
- Shift+click extends the selection; Alt+click adds a caret.
- The wheel scrolls (Shift+wheel scrolls sideways).

## Settings

Open them with Settings in the top bar or Ctrl+,. Changes apply at once and are saved automatically, on Windows in `%APPDATA%\wamsoft\kakupad\settings.json`.

### Editor

| Setting | Default | Meaning |
|---|---|---|
| Font size | 15 pt | text size in the editor |
| Line height | 1.5 | times the font size |
| Show line numbers | on | line numbers on the left |
| Highlight the caret's row | on | a light band behind the caret's row |
| Tab width | 4 columns | tab stops, and one indent level |
| Tab key inserts | tab | a tab or spaces |
| Auto indent | on | a new line keeps the previous line's indent |
| Undo typing in runs | on | off: undo takes back one input at a time |
| Colour code | on | with the language on Auto, colour by the language from the file name |
| Wrap in code mode | off | Alt+Z toggles it for now |
| Wrap in prose and Markdown mode | on | |
| Rows per wheel notch | 3 | |

### Viewer

| Setting | Default | Meaning |
|---|---|---|
| Font size | 16 pt | text size in the preview |
| Writing direction | horizontal | for the prose preview |
| Set Latin text as English | on | runs of Latin letters are set the English way; text marked with a language uses that language |
| Set Japanese “ ” as vertical quotes | on | in vertical text, “ ” inside Japanese become 〝 〟 |
| Upright digits (tate-chu-yoko) | 2 digits | in vertical text, numbers up to this many digits fit in one character |
| Upright capital abbreviations | off | in vertical text, abbreviations like PDF or OS stand letter by letter |

### System

| Setting | Default | Meaning |
|---|---|---|
| Language | System | Japanese or English |
| Follow the OS display scale | on | off: draw 1:1, ignoring the display scale |
| Reset all settings | | page settings included |

The page settings (paper and so on) are changed on the left of the PDF screen, not in the settings.

Whoever distributed kakupad may have set the defaults (`"defaults"` in `kakupad.json`). Settings you change yourself always win.

## Command line

| Option | Meaning |
|---|---|
| `kakupad file` | start with that file open |
| `--settings path` | use another settings file |
| `--no-dpi-scale` | ignore the OS display scale |
| `--scale factor` | start at this scale (such as 2) |
