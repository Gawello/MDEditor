# Obsidian feature map and long-term roadmap

Everything Obsidian (desktop, version 1.15.1) offers, compared with MDEditor, as the long-term plan for the app.
The list comes from Obsidian 1.15.1 itself (its core plugins and every option in its settings) and from its
documentation. Update the status column whenever a feature lands. Every right-click menu, panel control, popup,
command and setting is listed entry by entry in [obsidian-ui-inventory.md](obsidian-ui-inventory.md); the rows
below are the features those entries add up to.

**Status:** ✅ done · 🟡 partly done · ❌ missing · ➖ not planned (a paid service, platform-specific, or
against a product decision in [CLAUDE.md](../CLAUDE.md)).
**Priority:** P1 next, P2 later, P3 nice to have. **Effort:** S (days), M (a week or two), L (a month or more).

Product decisions that shape this list: an optional vault with any folder and any file besides it, one live-preview
pane per tab, and any text file can be edited, not just Markdown.

## 1. Markdown syntax and rendering

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Live Preview (rendered, markers on the cursor line) | ✅ | Core of the app | | |
| Source mode (raw Markdown, still highlighted) | ✅ | Ctrl+E (View → Live Preview) toggles it for notes | | |
| Reading view (rendered, read-only, no markers anywhere) | ✅ | View → Reading Mode; no math or footnotes yet | | |
| Headings, bold, italic, strikethrough, `==highlight==`, inline code | ✅ | | | |
| Colored highlights (red, orange, yellow, green, blue, purple; new in 1.15) | ✅ | `==🔴text==`, as Obsidian writes it | | |
| Bullet, numbered and task lists, nested | ✅ | | | |
| Custom task statuses (`[/]`, `[-]`, `[>]`…) | ✅ | Any character; `/ - > < ! ?` get their own marks, `x` and `-` strike the text | | |
| Tables with rich editing | ✅ | Row/column menus, sort, alignment, Prettify | | |
| Code blocks with syntax colors | ✅ | ~22 languages | | |
| Math (`$…$`, `$$…$$`, MathJax) | 🟡 | MicroTeX covers most LaTeX; no MathJax extensions | P3 | M |
| Mermaid diagrams | 🟡 | Native renderer: flowchart, sequence, state, class, ER, Gantt, mind map, timeline, user journey, quadrant, XY chart, git graph, sankey, pie (also in PDF/HTML export). Missing: block, C4, architecture, requirement, kanban and the rest; click handlers | P2 | L |
| Callouts (`> [!type]`, foldable `+`/`-`) | ✅ | Missing: icons, nested callouts, custom types | P2 | S |
| Comments `%%…%%` | ✅ | | | |
| Footnotes `[^1]` | ✅ | Superscript, hover text, Ctrl+click to definition | | |
| Inline footnotes `^[text]` | ✅ | Raised in place; listed in View → Footnotes as ^1, ^2… | | |
| Horizontal rules, blockquotes | ✅ | | | |
| HTML character references (`&rarr;`) | ✅ | | | |
| Inline HTML (`<span>`, `<details>`, `<iframe>`) | 🟡 | `<sub>`, `<sup>`, `<u>`, `<kbd>`, `<mark>`, `<b>`/`<strong>`, `<i>`/`<em>`, `<s>`/`<del>` shown formatted (tags without attributes); no `<br>`, `<span>`, blocks | P3 | M |
| Images `![](…)`, `![[…]]`, with width `\|300` | ✅ | Local files only | | |
| Remote (http) images | ✅ | Disk cache, can be turned off | | |
| Embedded notes `![[Note]]` and sections `![[Note#Heading]]` | ✅ | | | |
| Embedded blocks `![[Note#^id]]` | ✅ | | | |
| Embedded PDF, audio, video | 🟡 | `![[doc.pdf#page=N]]` shows the page (Qt Pdf); audio/video would need QtMultimedia | P3 | M |
| Embedded search results (` ```query `) | ✅ | Drawn in place: matching files with their lines, kept up to date | | |
| Strict line breaks option | ✅ | Off by default, as in Obsidian: line breaks inside paragraphs show in the reading view, exports, embeds and previews | | |
| Right-to-left text | ❌ | | P3 | S |

## 2. Editing

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Smart lists (continue, indent with Tab) | ✅ | | | |
| Auto-pair brackets and quotes | ✅ | Also in plain-text files | | |
| Auto-pair Markdown syntax (`**`, `` ` ``, `==`) | ✅ | Wraps a selection; `` ` `` pairs | | |
| Fold headings | ✅ | | | |
| Fold indentation (lists) | ✅ | | | |
| Line numbers | ✅ | View → Line Numbers | | |
| Indentation guides for lists | ✅ | Settings → Editor | | |
| Indent with tabs or spaces, tab width | ✅ | Settings → Editor → Indentation (width, tabs or spaces) | | |
| Spell checking | ✅ | Hunspell, several languages | | |
| Multiple cursors (Alt+click, Ctrl+D…) | ❌ | Hard in QPlainTextEdit | P3 | L |
| Vim key bindings | ❌ | | P3 | L |
| Slash commands (`/` menu in the text) | ✅ | The menu commands | | |
| Convert pasted HTML to Markdown | ✅ | Paste and drop; Ctrl+Shift+V pastes plain text | | |
| Paste and drop images (saved as attachments) | ✅ | | | |
| Drop files to link them | ✅ | Notes as [[links]], other files as relative links | | |
| Find and replace with regular expressions | ✅ | | | |
| Inline title (file name editable above the note) | ✅ | Doesn't scroll with the note | | |
| Formatting commands and toolbar (Format menu) | ✅ | Plus right-click menus | | |
| Word and character count | ✅ | | | |
| Move line up / down, delete paragraph (Ctrl+D) | ✅ | Alt+↑/↓ | | |
| Toggle checkbox (Ctrl+L), cycle bullet → checkbox → plain | ✅ | | | |
| Follow the link under the cursor from the keyboard (Alt+Enter; Ctrl+Enter in a new tab) | ✅ | Ctrl+Alt+Enter: other pane | | |
| Insert current date / time | ✅ | Format → Insert → Current Date / Current Time | | |
| "Search for “selection”" in the right-click menu | ✅ | | | |
| Image right-click menu: copy image, swap file, remove, delete file; resize by dragging | ✅ | No "swap file" | | |
| Callout right-click: change type (Info, Tip, Warning…), edit | ✅ | Callout Type submenu | | |
| Edit link / edit tag dialogs, "Delete footnote and reference" | 🟡 | Delete footnote and references (right-click a reference, or a footnote in the Footnotes panel); no edit dialogs | P3 | S |
| Prettify / format code | ✅ | MDEditor extra: JSON, XML, CSS, C-like, Python, tables | | |

## 3. Links and knowledge graph

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| `[[Wiki links]]` and `[text](path.md)`, Ctrl+click opens | ✅ | Resolved anywhere in the open folder | | |
| Link autocomplete while typing `[[` | ✅ | Notes, aliases, files, `#` headings, `#^` block ids | | |
| Links to headings `[[Note#Heading]]` | ✅ | Also `#^block`, `[[#Heading]]`, slugs in Markdown links | | |
| Block references `^id` and `[[Note#^id]]` | ✅ | Picking a block without an id gives it one | | |
| Aliases (`[[Note\|alias]]`, `aliases:` property) | ✅ | Links and the quick switcher find notes by alias | | |
| Click a link to a missing note to create it | ✅ | Where new notes go (Settings → Notes); unresolved links aren't dimmed yet | | |
| Update links when a file is renamed or moved | ✅ | Ask / always / never; folders too; open and closed notes | | |
| Rename a heading and update the links to it | ✅ | Right-click a heading: Rename This Heading…; [[Note#H]], [x](Note.md#slug), [[#H]] follow | | |
| Link right-click: open in new tab / to the right / in new window; act on the target (rename, move, bookmark, reveal) | 🟡 | Open, to the right, copy address and path, reveal, rename; no move/bookmark | P3 | S |
| New link format option (shortest / relative / absolute), wiki or Markdown links | ✅ | Settings → Notes; used by drops, pasted images and [[ suggestions | | |
| Backlinks (linked mentions), also under the note | 🟡 | Side panel and status bar count; not under the note | P3 | S |
| Unlinked mentions (with "Link" button) | ✅ | Names and aliases, whole words, outside code and links | | |
| Outgoing links pane | ✅ | Existing and not-yet-created notes | | |
| Page preview on hover (Ctrl+hover on a link) | ✅ | In the editor; not yet in panels | | |
| Graph view | ✅ | Force layout, drag, zoom, open by click | | |
| Local graph with depth | ✅ | 1–5 | | |
| Graph filters (tags, attachments, orphans, existing files), groups with colors, forces settings, arrows | 🟡 | All but text fade and node size | P3 | S |
| Graph timelapse animation | ✅ | Animate: notes appear in the order they were created | | |
| Tags `#tag`, nested `#a/b` | ✅ | Pills in the text, Tags pane with counts | | |
| Tag autocomplete | ✅ | Most used first | | |
| Rename a tag everywhere | ✅ | Tags pane right-click → Rename Tag…: inline, nested and front matter tags | | |

## 4. Properties (frontmatter)

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| YAML frontmatter shown as properties | ✅ | Read-only rendering; raw YAML on the cursor | | |
| Property editor with types (text, list, number, checkbox, date, date & time) | ✅ | File Properties pane: a field per type (pills for lists and tags, a calendar for dates), type menu (type, cut, copy, paste, remove), Add property (Ctrl+;), Add alias, sort, clear; types apply to every note; values that don't fit the type are shown as written with a warning. Not inside the note itself (the front matter stays YAML there) | | |
| Property name and value autocomplete | ✅ | In the YAML front matter; `[[` in values suggests notes | | |
| Properties view (all properties in the folder, counts) | ✅ | Keys and values, a click searches | | |
| `tags`, `aliases`, `cssclasses` special properties | ✅ | `tags` counted and edited as tags, `aliases` used by links and the quick switcher; `cssclasses` has no meaning here | | |
| Show properties: visible / hidden / source | ✅ | Settings → Editor → Properties in notes (hidden: File Properties edits them) | | |

## 5. Navigation and search

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Quick switcher (Ctrl+O), create a note from it | ✅ | | | |
| Quick switcher: aliases, headings (`#`), attachments filter | 🟡 | Aliases; `Note#heading` and `#heading` (the current note) list headings; no attachments filter | P3 | S |
| Command palette (Ctrl+P) | ✅ | | | |
| Pinned commands, recently used first | ✅ | Right-click a command → Pin Command; pinned first, then recently used | | |
| Search in the folder | ✅ | Text, match case, regex, tag results | | |
| Search operators (`path:`, `file:`, `tag:`, `line:`, `section:`, `block:`, `task:`, `[property:value]`) | ✅ | | | |
| Explain search, sort results, more context, copy results | 🟡 | ⋯ in the search panel: sort (name, modified, created), collapse results, copy results as links; no explain or more context | P3 | S |
| Navigation history: Back / Forward (Alt+←/→) | ✅ | Window-wide, across tabs and panes; mouse side buttons | | |
| Bookmarks: files and folders | ✅ | | | |
| Bookmarks: searches, headings, graphs, groups | 🟡 | Headings (outline right-click, Go menu), searches (☆ in the search panel, Go menu) and groups (right-click: New Group, Move to Group; a click folds); no graphs | P3 | S |
| Outline (table of contents, auto-scroll to the current section) | ✅ | | | |
| Outline: filter, collapse all, drag a heading to move its section | ✅ | Dragging moves the section (one undo step), keeping blank lines between sections | | |
| Tags pane: sort by name / frequency, nested or flat, filter | ✅ | By name or count, nested or flat (right-click), a filter field | | |
| Footnotes pane, file properties pane, all properties pane | ✅ | View → Footnotes, File Properties, All Properties | | |
| Random note | ✅ | Go → Open Random Note | | |
| Recent files | ✅ | File → Open Recent | | |
| Default file to open at startup (last session / new note / a file / daily note) | ✅ | Settings → Notes → Open at startup | | |

## 6. Files and folders

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| File explorer: create, rename, move (drag), duplicate, delete | ✅ | | | |
| Sort by name / modified / created | ✅ | ⇅ in the folder panel | | |
| Explorer toolbar: auto-reveal current file, expand / collapse all, filter | ✅ | The current file is always shown; collapse all; ⌕ filters by name (closed folders too, searched in the background) | | |
| Select several files (Ctrl/Shift+click): move, delete, bookmark, new folder with them | ✅ | No "new folder with them" | | |
| "Search in folder" on a folder | ✅ | | | |
| Copy path relative to the open folder, as an app URL | ✅ | Full path, relative to the folder, file name, `mdeditor://` link | | |
| Multiple vaults, vault switcher | 🟡 | One optional vault (File → Open Vault…, Close Vault), the Files section browses any other folder; recent folders in File → Open Recent | | |
| Default location for new notes / attachments, attachment subfolder | ✅ | Settings → Notes / Editor | | |
| Excluded files (hidden from search, graph, switcher) | ✅ | Folders and patterns; out of the index entirely | | |
| Delete to system trash / `.trash` folder / permanently, confirm deletion | ✅ | Settings → Notes → Deleted files; asking can be turned off (it still asks when unsaved changes would go) | | |
| Delete attachments with the note | ✅ | Deleting a note offers to delete the files it embeds that no other note links to | | |
| Show all file types | ✅ | Every text file opens; binary files go to their app | | |
| Open in default app, reveal in file manager, copy path | ✅ | | | |
| File recovery (snapshots of notes, browse and restore) | ✅ | On open and save; interval and days in Settings | | |
| Note composer (merge notes, extract selection to a new note) | ✅ | Extract selection or heading; merge into | | |
| Unique note creator (timestamp prefix, Zettelkasten) | ✅ | File → New Unique Note (yyyyMMddHHmm) | | |
| Format converter / importer (Roam, Notion, Bear, Evernote…) | ❌ | | P3 | L |
| Download remote attachments into the folder | ✅ | File → Download Attachments: web images saved to the attachment folder, links rewritten (one undo step) | | |

## 7. Workspace and layout

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Tabs, reorder, close others, restore session | ✅ | | | |
| Split panes | ✅ | Any number, right or down, nested; the same note in several panes stays in sync; Move to Pane | | |
| Undo close tab (Ctrl+Shift+T) | ✅ | | | |
| Go to tab 1–8 (Ctrl+1…8), last tab (Ctrl+9) | ✅ | | | |
| Tab list drop-down (all open tabs, close all, bookmark all) | ✅ | ⌄ next to the table button | | |
| "Open linked view" for a note: its local graph, backlinks, outline, properties beside it | 🟡 | View → Local Graph; backlinks, outline and properties are sidebar pages following the current note | P3 | S |
| Status bar: backlink and property counts, editing mode switch | 🟡 | Backlinks, words, editing mode (live preview / source / reading), encoding; no property count | P3 | S |
| Window always on top | ✅ | View → Always on Top | | |
| Pinned tabs | ✅ | Tab menu Pin/Unpin, File → Toggle Pin Tab; a pin instead of the close button (click unpins); Ctrl+W, middle click and Close Others/All skip them; never reused; kept in the session | | |
| Stacked tabs | ❌ | | P3 | M |
| Linked panes (one follows the other) | ❌ | | P3 | M |
| Pop-out windows | ✅ | Tab menu / View: Move Tab to New Window, Open Tab in New Window; menu shortcuts work there; restored with the session and workspaces | | |
| Left and right sidebars with tabs | ✅ | Left: Favorites, Vault and Files sections; right: outline, search, tags and more | | |
| Drag views between sidebars | ❌ | | P3 | M |
| Workspaces (save and restore layouts) | ✅ | File → Workspaces: save, open, delete; panes and their tabs, pins, current tab, folder, panels | | |
| Tab title bar / breadcrumbs, "editing mode" in the status bar | ❌ | | P3 | S |
| Ribbon (icon bar) | ➖ | Menus and the palette cover it | | |
| Full screen / focus mode | 🟡 | View → Full Screen (F11); no focus mode | P3 | S |

## 8. Bigger views (core plugins)

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Canvas (`.canvas`, JSON Canvas: cards, notes, media, groups, arrows) | 🟡 | Same file format, written byte-faithfully. Cards (text, file, link), groups, labeled colored arrows, editing, drop, undo. Snap to grid, export as image, convert card to file. Align menu (align, arrange in a row / column / grid, distribute, justify). Missing: web page previews (link cards show the address) | P2 | L |
| Bases (`.base`: table and card views of notes by properties, filters, formulas) | 🟡 | Tables, cards and lists (markers, nested properties, separator), filters, formulas, sort, group, limit, summaries, editable property cells; expressions checked against Obsidian 1.15. Also ```base blocks in notes (a table image, `this` = the note). Missing: interactive embedded bases, filter editor UI, rich cell rendering (links as chips, images) | P2 | L |
| Slides (presentation from `---`-separated notes) | ✅ | View → Start Presentation, tab menu; rendered like the reading view | P3 | M |
| Audio recorder (record into an attachment) | ❌ | QtMultimedia | P3 | M |
| Web viewer (open web links in a tab, save as note) | ❌ | Needs QtWebEngine (large) | P3 | L |
| PDF viewer with annotations links | 🟡 | Viewer tab (Qt Pdf): pages, zoom, outline, search, copy page text, passwords, `#page=N` links. Missing: text selection, annotations, links to a selection (`#selection=`), dark mode | P3 | M |
| Footnotes view (all footnotes of the note) | ✅ | View → Footnotes | | |
| Daily notes (folder, date format, template) | ✅ | | | |
| Templates (folder, `{{title}}`, `{{date}}`, `{{time}}`) | ✅ | | | |
| Calendar for daily notes | ✅ | Right sidebar → Calendar (View menu): days with a daily note marked, a click opens or creates it | | |

## 9. Appearance and settings

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Light / dark / system, themes | ✅ | 8 built-in, JSON themes | | |
| Accent color | ✅ | Settings → Appearance (over any theme, the system one included) | | |
| Interface font, text font, monospace font | ✅ | Settings → Appearance | | |
| Font size, quick size change (Ctrl+wheel), zoom level | ✅ | Font size in Settings; Zoom In/Out, Ctrl+wheel, View → Reset Zoom (Ctrl+0) | | |
| Readable line length | ✅ | | | |
| Community theme browser | ❌ | | P3 | M |
| CSS snippets | ➖ | Qt widgets, not HTML; themes are JSON | | |
| Customizable hotkeys (search, conflicts) | ✅ | Menu commands; one shortcut each | | |
| Interface language (translations) | ✅ | English and Polish (Settings → Appearance), the system's by default; Qt Linguist files in `translations/` | | |
| Native menus, window frame, translucency, custom app icon | ➖ | | | |

## 10. Extensibility and integration

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Plugins | 🟡 | JavaScript plugins: commands, formatters, events, themes; much smaller API | P2 | L |
| Community plugin browser and updates | ❌ | Needs a plugin registry | P3 | L |
| Restricted mode (plugins off) | ✅ | Plugins are off until enabled | | |
| `obsidian://` URI scheme (open, new, search) | ✅ | `mdeditor://open?path=` / `file=` (with `#heading`), `new?name=&content=&append=`, `search?query=`; registered by the installers; Copy Path → App Link | | |
| Command-line interface | 🟡 | Opens files given on the command line | P3 | S |
| Export to PDF | ✅ | A4; no math rendering or footnotes yet | P3 | S |
| Export to HTML, print, copy as HTML | 🟡 | Export to HTML; no print | P3 | S |

## 11. Services and platforms

| Obsidian | MDEditor | Notes | Prio | Effort |
|---|---|---|---|---|
| Sync (paid, end-to-end encrypted, version history) | ➖ | Google Drive through rclone instead | | |
| Publish (paid website hosting) | ➖ | An HTML export could cover simple cases | | |
| Mobile apps (Android, iOS), mobile toolbar | ➖ | Desktop only for now | | |
| Account, licenses, keychain for secrets | ➖ | | | |
| Automatic updates | ✅ | Windows setup and AppImage install themselves | | |
| Help vault, "What's new" after an update | ❌ | Show the release notes once after updating | P3 | S |

## MDEditor features Obsidian doesn't have

Edits any text file (code, config, logs) with syntax colors; keeps the encoding, BOM and line endings of legacy
files (Windows-1250 and others); Prettify for code and tables; table and symbol/emoji pickers; works on slow and
network drives without freezing; Google Drive folder through rclone; no vault needed.

## Proposed order

Each milestone is a release (minor version), so the in-app updater delivers it.

1. **0.4 – Links that work both ways**: Back/Forward history, backlinks and outgoing links panes, `[[` autocomplete
   (notes, headings), heading links that scroll, create a note from a missing link, update links on rename/move,
   page preview on hover, link right-click menu (open in new tab / to the right, act on the target), undo close tab.
2. **0.5 – Writing comfort**: auto-pair brackets and Markdown, convert pasted HTML, slash commands, tag and
   property autocomplete, inline title, line numbers, drop any file as a link, remote images, move line up/down,
   toggle checkbox (Ctrl+L), follow link from the keyboard, "Search for selection", image menu and resizing.
3. **0.6 – Safety and power use**: file recovery snapshots, customizable hotkeys, export to PDF (then HTML and
   print), excluded files, new note and attachment locations, explorer sorting, auto-reveal, multi-selection and
   "Search in folder", Ctrl+1…9 for tabs, recent folders.
4. **0.7 – Structure**: block references and block embeds, typed property editor and Properties view, search
   operators, graph filters/groups/depth, note composer, Reading view.
5. **0.8 – Layout**: any number of split panes, pop-out windows, pinned tabs, workspaces, bookmarks for searches
   and headings, interface translation (Polish).
6. **1.0 and later – Big views**: Canvas (JSON Canvas), Bases, Slides, Mermaid, PDF viewer and embeds, audio
   recorder, plugin API growth and a plugin/theme browser.
