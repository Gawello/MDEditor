# MDEditor

A lightweight, cross-platform Markdown editor with **live preview in a single pane**, inspired by Obsidian.
No split view and no vault: open any `.md` file from anywhere on disk and the text formats itself as you type.
The line under the cursor shows raw Markdown; every other line is rendered.

Written in C++20 with Qt 6 Widgets. Runs on Windows and Linux.

## Features

- Live preview: headings, **bold**, *italic*, ~~strikethrough~~, ==highlight==, `inline code`, simple inline HTML
  (`<sub>`, `<sup>`, `<u>`, `<kbd>`, `<mark>`), fenced code blocks,
  quotes, bullet/ordered lists (with indentation guides), task lists with clickable checkboxes (and custom statuses: `[/]` half done, `[-]`
  cancelled, `[>]` forwarded, `[!]`, `[?]`…), horizontal rules
- Any text file: Markdown files open with the live preview, other text files (code, config, logs, `.txt`) as
  plain text in a monospace font. View → Live Preview (Ctrl+E) switches notes to source mode (every marker shown, colors kept) and other files to Markdown, per tab, View → Word Wrap (Alt+Z) too.
  PDFs open in a viewer tab (below); other files that aren't text (images, archives) open in their default application
- PDF viewer: pages one under another, page number and ‹ › buttons, zoom (Fit Width, Fit Page, steps, Ctrl+wheel,
  View → Zoom In/Out), the document's outline (☰), Find (Ctrl+F) with the matches highlighted, Copy Text of a page,
  password-protected files. `[[doc.pdf#page=3]]` opens page 3; `![[doc.pdf]]` / `![[doc.pdf#page=2]]` in a note shows
  the page. Split panes, pop-out windows and the session work as for notes. Needs Qt's optional Qt Pdf module at
  build time (without it PDFs open in the system's viewer)
- Obsidian-style right-click menu: open or copy a link, Add Link / Add External Link (Ctrl+K), Format (bold,
  italic, strikethrough, highlight, code, Clear Formatting), Paragraph (lists, task list, headings 1–6, body,
  quote), Insert (table, callout, code block, horizontal rule, footnote, symbol), Paste as Plain Text
  (Ctrl+Shift+V). Inside a table: add, duplicate, move and delete rows and columns, align a column, sort by a
  column, delete the table
- Tables rendered as an aligned grid (column alignment, inline formatting in cells); click a cell to edit
  the Markdown, Tab / Shift+Tab move between cells, Enter adds a row. The table button (top right) or
  Format → Insert → Table… opens a Word-style grid to insert an empty table
- Symbols and emoji: the Ω button next to the table button, or Format → Insert → Symbol or Emoji…, opens a drop-down that stays
  open while you insert several in a row, and closes when you click elsewhere, press Esc or leave the application
- Images: a line holding only `![alt](path)` or `![[path]]` shows the image, scaled to the text column; images from
  the web (`https://…`) are downloaded and cached (Settings → Editor can turn that off).
  Set a width with `![[img.png|300]]` or `![alt|300](img.png)`. Paths are relative to the Markdown file.
  Dropping or pasting image files inserts links to them; pasting a screenshot or a copied image saves it
  as `assets/pasted-image-<timestamp>.png` next to the note and links it
- Math: `$inline$` and `$$display$$` TeX formulas rendered in place (MicroTeX), source shown while editing;
  `%%comments%%` dimmed. Format → Math / Comment, Insert → Math Block
- Mermaid diagrams: a ` ```mermaid ` code block is drawn in place (natively, no browser engine): flowcharts
  (shapes, labeled and dotted/thick links, subgraphs, `classDef`/`style` colors, any direction), sequence diagrams
  (actors, notes, loop/alt/opt/par blocks, activations, autonumber), state diagrams (composite states, forks),
  class diagrams (members, relations, cardinalities), entity relationship diagrams, Gantt charts (sections, dates,
  durations, `after`, done/active/crit, milestones), mind maps, timelines, user journeys, quadrant charts, XY (bar and
  line) charts, git graphs, sankey diagrams and pie charts. Click the diagram to edit its source. Other
  diagram types stay code. Diagrams go into PDF and HTML exports as images
- Canvas (`.canvas`, the JSON Canvas format Obsidian uses, so boards open in both apps): File → New Canvas or the
  folder panel's New Canvas. Text cards in Markdown, cards for notes (their text), images, PDFs and web links,
  groups, arrows with labels and colors. Double-click the background for a card, a card to edit or open it; drag
  cards to move them, their corner to resize, a dot on a side to draw an arrow; right-click for colors, groups and
  more; drop files from the folder panel or the desktop. The wheel scrolls, Ctrl+wheel zooms, Shift+1 fits it all,
  the middle button or Space+drag pans. Cards snap to a 20 px grid (background menu), Align lines several cards up (or spaces them evenly), a text card can become a note
  (Convert to File…), and the whole board can be saved as a PNG (Export as Image…). Undo, saving and split views work as for notes; the file is written the way
  Obsidian writes it, changing only what was edited
- Bases (`.base`, Obsidian's format): tables, cards and lists of the open folder's files, chosen by filters
  (`file.hasTag("book")`, `pages > 300`, and / or / not), with formulas, sorting, grouping, a limit and column
  summaries (Average, Sum, Min, Max, Median, Earliest, Checked, …). The expression language follows Obsidian's
  (`file.*`, note properties, `formula.*`, string / number / date / list methods, date arithmetic like
  `started + "1 week"`), checked against what Obsidian 1.15 shows. Click a column to sort, right-click it to hide,
  summarize or group; Properties picks the columns; `+` adds a view. Property cells are editable and change the
  note's front matter. File → New Base, or the folder panel's New Base. A ` ```base ` block in a note is drawn as
  a table of its first view (`this` is the note: `file.hasLink(this.file)` lists the notes linking to it)
- ` ```query ` blocks (Obsidian's embedded search): the matching files with their lines, drawn in the note and kept up to date
- Presentations (View → Start Presentation, or the tab's menu): the note full screen, one slide at a time, slides
  separated by `---` lines; arrows, Space, Page Up/Down, Home/End or a click move between them, Esc ends (back in the
  note at the last slide shown). Images, tables and diagrams are drawn
- Syntax colors for code files and fenced code blocks (C/C++, C#, Java/Kotlin, JS/TS, Python, Go, Rust, SQL,
  shell, PowerShell, PHP, Ruby, Lua, CMake, Makefile, JSON, YAML, INI/TOML, CSS, XML/HTML, diff, Mermaid)
- Any encoding: UTF-8/16 with or without BOM and legacy code pages (Windows-1250 etc.) are detected and saved
  back unchanged; the status bar shows encoding and line endings and can reopen or save in another
- Spell checking (Hunspell) in several languages at once, Polish and English dictionaries included:
  suggestions, Add to Dictionary and Ignore in the right-click menu; languages in Settings → Editor
- Links: `[text](url)`, bare URLs and `[[wiki links]]`. Ctrl+click or Alt+Enter opens them (relative links resolve next to
  the current file), Ctrl+Alt+click or Ctrl+Alt+Enter in the next pane (a new one to the right if there is none). `[[Note#Heading]]`, `[[Note#^block]]`,
  `[[#Heading]]` and `[x](Note.md#heading-slug)` scroll to the heading or block; `[[Note]]` also finds a note by
  its `aliases:`; following a link to a note that doesn't exist creates it where new notes go
- Tags pane: nested (or flat) tags with their counts, sorted by name or count, with a filter; right-click → Rename Tag… renames it in every note
  (`#tag`, `#tag/child` and front matter lists)
- Footnotes (View → Footnotes; inline `^[text]` ones too): the note's footnotes with their text; click one to go to its reference or definition,
  right-click to delete it with its references (also on a reference in the note)
- Backlinks (View → Backlinks, or the "N backlinks" button in the status bar): the notes linking to this one with
  their lines, and unlinked mentions of its name or aliases with a Link button that turns one into a `[[link]]`
  (closed notes are changed on disk with their own encoding and line endings). View → Outgoing Links lists this
  note's links, those to notes not created yet apart. Ctrl+hover over a link previews the note
- Right-click a heading → Rename This Heading…: links to it (`[[Note#Heading]]`, `[x](Note.md#heading)`, `[[#Heading]]`)
  follow, in this note and the others
- Renaming or moving a note or folder in the open folder updates the links to it (and the relative links of the
  notes it holds): asked first by default, or always / never (Settings → Notes)
- Images: drag an image's right edge to resize it (the width goes into the link, `![[pic.png|300]]`); right-click
  it to open, copy, reveal, reset its size, remove the link or delete the file
- The note's name is shown as a title above it; editing it renames the file (links follow)
- Folder panel: sort by name or modification time (⇅, folders first, natural number order), collapse all (⊟),
  ⌕ filters the tree by name (folders with matches open), Ctrl/Shift+click to select several items and move,
  bookmark or delete them together, Search in Folder on a folder
- What opens at startup (Settings → Notes): the last session's tabs, a new note, today's daily note or a given file
- Where new notes go (the open folder, the current note's folder or a given one) and where pasted images go (a
  subfolder, next to the note, or a folder in the open folder); File → Open Recent lists recent folders too
- New links (dropped files, pasted images, `[[` suggestions) as Obsidian makes them: `[[wiki]]` or Markdown links, by the
  shortest path, a relative one or one from the open folder (Settings → Notes)
- File → Download Attachments saves a note's images from the web into its attachment folder and points the links
  at the copies
- Deleted files go to the system trash, the folder's `.trash` or away for good (Settings → Notes), with or without
  asking first (a note's own attachments, embedded nowhere else, can go with it); names starting with a dot (`.trash`, `.obsidian`) aren't shown in the folder panel
- Excluded files (Settings → Notes): folders and patterns left out of search, the graph, suggestions and backlinks
- Settings → Hotkeys: every menu command's shortcut can be changed or removed (search by name or key, conflicts
  pointed out, Reset for the default)
- Smaller Obsidian commands: Insert → Current Date / Current Time, Go → Open Random Note, File → New Unique Note
  (a timestamp name), View → Full Screen (F11) and Always on Top; the command palette lists recently used commands first;
  the ⌄ button lists the pane's tabs (Close All, Bookmark All); the status bar switches live preview / source / reading
- Version history (File → Version History): a copy of each note is kept when it's opened and when it's saved (at
  most every 5 minutes, for 7 days; Settings → Notes), and any of them can be brought back
- File → Export to PDF (A4) or HTML: the note rendered without its front matter, with embedded notes' text, callout
  titles, and images fitted to the page (width hints kept)
- View → Reading Mode: the note rendered read-only (callouts, embedded notes, images), its links clickable
- Line numbers (View → Line Numbers, or Settings → Editor), next to the text column
- Slash commands: `/` at the start of a line or after a space lists every menu command, filtered as you type;
  Enter runs it (Settings → Editor)
- Suggestions while typing: `[[` lists the notes and files of the folder (and aliases), `[[Note#` its headings,
  `[[Note#^` its paragraphs and list items (one without an id gets `^abc123` added when picked), `#ta` the tags in use, and in the front matter the property names and values the
  folder's notes use; ↑↓ to choose, Enter or Tab to insert, Esc to close
- Smart lists: Enter continues the list, Enter on an empty item ends it, Tab / Shift+Tab indent
- Note composer (Edit menu): Extract Selection / Extract Heading to a new note (a link stays in its place), Merge
  Note Into another (its text at the end, links to it point there, the file goes to the trash)
- Line commands (Edit menu): Move Line Up / Down (Alt+↑ / Alt+↓, folded sections move as a whole), Delete Line
  (Ctrl+D), Toggle Checkbox (Ctrl+L: a line becomes a task, a task is checked or unchecked), Cycle List Item
- Brackets and quotes close themselves (`(`, `[`, `{`, `"`, `'` at the start of a word, `` ` ``), typing the closing
  one steps over it, Backspace in an empty pair removes both; a selection is wrapped by typing `*`, `=`, `~`, `$`,
  `` ` `` or a bracket (Settings → Editor)
- Files dropped into a note become links (`[[Note]]`, or a relative link for other files; images are shown);
  dropped on the tab bar they open. Right-click a selection: Search for “…” in the folder
- Formatted text pasted or dropped from web pages, Word or Excel becomes Markdown (headings, emphasis, links, images,
  lists, tables, code); Ctrl+Shift+V pastes plain text. Copying gives the Markdown itself, as plain text
- Colored highlights as in Obsidian 1.15 (`==🔴text==`, Format → Highlight Color: red, orange, yellow, green, blue,
  purple), the emoji hidden and the text on the color
- Formatting shortcuts: Ctrl+B, Ctrl+I, Ctrl+\`, Ctrl+Shift+X (strike), Ctrl+Shift+H (highlight)
- Find and replace (Ctrl+F / Ctrl+H, F3 / Shift+F3): match case, whole word, regular expressions with `$1`
  groups, all matches highlighted, Replace All as one undo step
- Quick switcher (Ctrl+O): type part of a name to open any file in the folder, or Shift+Enter to create the note;
  `Note#` lists that note's headings, `#` the current note's;
  the file dialog is Ctrl+Alt+O. Command palette (Ctrl+P): every menu command by name
  (right-click one to pin it to the top)
- Go → Back / Forward (Alt+← / Alt+→, Ctrl+Alt+← / →, or the mouse's side buttons) through the notes and places
  visited, across tabs and panes; File → Reopen Closed Tab (Ctrl+Shift+T); Ctrl+1…8 go to a tab, Ctrl+9 to the last
- Right sidebar (Ctrl+Shift+B): Outline of the current note (Ctrl+Shift+L; drag a heading to move its section), Search in the folder (Ctrl+Shift+F, match
  case, regular expressions, and Obsidian's syntax: `"phrase"`, `-word`, `OR`, `path:`, `file:`, `tag:`, `line:(…)`,
  `section:(…)`, `block:(…)`, `task:`, `task-todo:`, `task-done:`, `match-case:`, `[property]`, `[property:value]`;
  ⋯ sorts results by name or time, collapses them, or copies them as a list of links);
  File Properties edits the note's front matter as typed fields (text, list, number, checkbox, date, date & time,
  tags; Ctrl+; adds one, the type menu changes the type for every note; the YAML in the note itself can be shown,
  hidden or left plain in Settings → Editor); All Properties lists the front matter keys
  and values in use, a click searching for them; Tags with their note counts, nested `#tags/like/this` included
- `#tags` shown as pills, YAML frontmatter shown as properties, `> [!note]` callouts as colored boxes (`[!tip]-`
  starts folded), footnotes `[^1]` as superscripts with the text on hover (Ctrl+click jumps to it)
- Folding: the chevron left of a heading, a list item with children or a callout hides what's under it; View →
  Toggle Fold (Ctrl+Shift+[), Fold All Headings, Unfold All (Ctrl+Shift+])
- `![[Note]]` and `![[Note#Heading]]` show that note (or section) in place; `[[links]]` find notes anywhere in the
  open folder
- Daily notes (File → Open Today's Note, Ctrl+Shift+D, or any day from View → Calendar) and templates (Format → Insert → Template…) with
  `{{title}}`, `{{date}}`, `{{time}}` and `{{date:dddd, D MMMM}}`; folders and date format in Settings → Notes
- Graph view (View → Graph View, Ctrl+G; View → Local Graph for the current note): notes and their links, laid out by a force simulation; drag, zoom, click to
  open, or only the current note and its neighbors (to a chosen depth). Settings beside it: a filter (path words or
  `tag:x`), color groups (a query and a color), Animate (notes appearing in the order they were created), tags, attachments and not-yet-created notes as nodes, orphans, arrows, and the four forces
- Word and character count in the status bar (of the selection, if any)
- Tabs (Ctrl+N new, Ctrl+W or middle click to close, Ctrl+Tab to switch); open tabs are restored on the next start.
  Pinned tabs (tab menu → Pin) show a pin instead of the close button and stay open through Ctrl+W, middle
  click and Close Others / All. File → Workspaces saves the layout (tabs in both panes, pins, open folder, panels)
  under a name and opens it again
- File → Open Recent with the last 10 files
- Left sidebar (Ctrl+Shift+E) in three sections that fold to their headers: Favorites (the bookmarks), Vault and
  Files. The vault (File → Open Vault…, Close Vault) is a fixed folder of linked notes: links, backlinks, search,
  tags and the graph work on it while Files browses any other folder; without a vault they follow the folder in
  Files. Both trees have the same right-click menu: it
  creates notes and folders, makes a copy, moves, renames (also F2, in place), deletes to the trash (also Del),
  copies paths and shows the file in the file manager; open tabs follow renamed and deleted files
- Tab right-click menu: close others / to the right / all, pin, split right / down, move to another pane, live
  preview, copy path, reveal in the folder panel, show in the file manager, open in the default app, bookmark,
  rename, move, delete
- Split view: any number of panes side by side and one above the other (View → Split Right / Down, also within a
  split); the same note can be open in several, edits show in all at once; the layout is restored on the next start.
  A tab can also go to a window of its own (tab menu or View → Move Tab to New Window / Open Tab in New Window)
- Bookmarks in the Favorites section (right-click → Bookmark on files, folders and tabs; drag to reorder; a folder
  opens in Files), also for
  headings (right-click in the outline, or Go → Bookmark Heading Under Cursor) and searches (the ☆ in the search
  panel, or Go → Bookmark Current Search), in groups if you like (right-click → New Group, Move to Group; click a
  group to fold it); drag files and folders in the tree to move them, or Move To…
- Files are saved exactly as typed: UTF-8 BOM and CRLF line endings are preserved, writes are atomic
- Settings (Ctrl+,): language, theme, editor font and size, line length, indentation, pasted images folder,
  formatting and plugins
- `mdeditor://` links open notes from other apps, like Obsidian's: `mdeditor://open?path=/abs/note.md`
  (or `file=` from the open folder, `#Heading` allowed), `mdeditor://new?name=Inbox&content=…&append=true`,
  `mdeditor://search?query=…`; Copy Path → App Link copies one for a file. The installers register the scheme
- English and Polish interface (Settings → Appearance → Language; the system's language by default)
- An accent color of your own over any theme; fonts for the text, the interface and code (Settings → Appearance),
  each the system's unless chosen; Ctrl+wheel or
  View → Zoom In/Out changes the text size, Reset Zoom (Ctrl+0) brings it back
- Themes for the whole app: System, Light, Dark, Obsidian, Solarized Light/Dark, Nord, Dracula, plus your own
  JSON themes ([docs/themes.md](docs/themes.md))
- Warns before overwriting a file changed elsewhere, and keeps working on slow [network drives](docs/network-drives.md)
- Connect a Google Drive folder from the app (File → Google Drive…), remembered across restarts and updates
- HTML entities such as `&rarr;` and `&#8594;` shown as their characters, in tables too
- Prettify (Shift+Alt+F) and Prettify Document (Ctrl+Shift+Alt+F), in the Format menu and the right-click menu: JSON (key order kept),
  XML/HTML, CSS, C/C++/Java/JavaScript/C#/Go (re-indent), Python (indentation), and Markdown table alignment
  (columns line up in the raw file in a monospace font, including CJK, emoji and combining marks).
  Uses clang-format, ruff/black, prettier or gofmt automatically when installed; optional format on save
- JavaScript plugins: commands, code formatters, events (open / before save / save) and themes, with a
  "Create plugin…" button ([docs/plugins.md](docs/plugins.md), [examples](examples/plugins))

## Installing

Download the latest release from the [Releases page](https://github.com/Gawello/MDEditor/releases):

- **Windows:** `MDEditor-<version>-win64.exe` (installer: Start menu and desktop shortcuts, "Open with" for
  `.md` files, uninstaller) or the portable `.zip`. The installer isn't code-signed, so SmartScreen may ask
  for confirmation ("More info" → "Run anyway").
- **Debian/Ubuntu:** `sudo apt install ./mdeditor_<version>_amd64.deb` (installs into `/opt/mdeditor` with
  its own Qt, adds the `mdeditor` command and a menu entry).
- **Other Linux:** `chmod +x MDEditor-<version>-x86_64.AppImage` and run it.

Help → Check for Updates… looks for a newer release (optionally at startup, once a day: Settings → Updates;
off by default). The Windows installer and the AppImage install it themselves (the setup runs, or the AppImage
is replaced in place); the `.deb` and the `.zip` link to the download. Packages are checked against the
SHA-256 digests GitHub publishes for release files.

Every CI run also uploads these packages as build artifacts. Releases are published automatically when a
tag `v<version>` matching the version in `CMakeLists.txt` is pushed.

## Building

Requirements: CMake ≥ 3.21, a C++20 compiler, Ninja, and Qt ≥ 6.5 (Widgets and Qml).

- **Windows:** install Qt 6.8 LTS with the [Qt Online Installer](https://www.qt.io/download-qt-installer)
  (MSVC 2022 64-bit or MinGW), then point CMake at it, e.g. `-DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64`
  (in CLion: *Settings → Build → CMake → CMake options*).
- **Debian/Ubuntu:** `sudo apt install qt6-base-dev qt6-declarative-dev cmake ninja-build g++`
- **Fedora:** `sudo dnf install qt6-qtbase-devel qt6-qtdeclarative-devel cmake ninja-build gcc-c++`

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --install build/release --prefix "$PWD/dist"   # bundles the Qt runtime; the prefix must be absolute
```

### Running from CLion (Windows)

Create a `CMakeUserPresets.json` (git-ignored) pointing at your Qt installation:

```json
{
  "version": 3,
  "configurePresets": [
    { "name": "qt-debug", "displayName": "Debug (Qt)", "inherits": "debug",
      "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.8.0/mingw_64" } }
  ]
}
```

Enable the *Debug (Qt)* profile in *Settings → Build, Execution, Deployment → CMake* and run the `MDEditor`
configuration. On Windows the build copies the Qt and MinGW runtime DLLs next to the executable and writes a
`qt.conf`, so the app starts straight from the build directory.

The `core` preset builds only the Markdown parser and its tests, with no Qt needed.

## Project layout

| Path | Contents |
|------|----------|
| `src/markdown/` | Qt-independent line and inline Markdown parser |
| `src/editor/` | `MarkdownEditor` (QPlainTextEdit) and the live-preview highlighter |
| `src/document/` | File loading and saving |
| `src/panels/` | Folder panel |
| `src/app/` | Main window |
| `tests/` | Parser unit tests, `tests/data/sample.md` for manual testing |
| `translations/` | Interface translations (Qt Linguist `.ts` sources and compiled `.qm`; `tools/update_translations.sh`) |

## Roadmap

[docs/obsidian-features.md](docs/obsidian-features.md) maps every Obsidian feature to its status here, with
priorities and the planned order of releases. [docs/obsidian-ui-inventory.md](docs/obsidian-ui-inventory.md) lists
every Obsidian right-click menu, panel, command and setting entry by entry.

## License

[MIT](LICENSE)
