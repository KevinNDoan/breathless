# breathless

breathless is a local word processor for Apple Silicon Macs. The Rust core manages files, search, autosave and history. Documents support paper sizes and a pageless layout. LaTeX projects have a source editor, compilation log and PDF preview. Manuscripts combine a writing desk, a binder for scenes and research, a corkboard and an outliner. All three editors work offline.

## Build and launch

Use macOS 13 or later, Xcode Command Line Tools and Rust 1.83 or later. Run these commands from the project directory.

```sh
rustup target add aarch64-apple-darwin
./scripts/bundle.sh
open target/breathless.app
```

The bundle script builds and locally signs the arm64 application. The first build downloads and prepares a private TeX Live runtime. Once Rust dependencies and TeX are staged, `./scripts/bundle.sh --offline` builds without network access. Move just `target/breathless.app` to run it elsewhere. For development, use `cargo run --target aarch64-apple-darwin`. Quit an older copy before opening another build. Only one process can write to a library at a time.

## Files

- Back and Forward retrace your steps through the library and open files. Click the folder beside the centered title to browse library sections, or use the chevron for file actions. The sidebar button opens the document outline and bookmarks, the LaTeX file tree or the manuscript binder. In compact windows the document outline becomes a jump menu.
- Choose New → Document (⌘N), Manuscript (⌥⇧⌘N) or LaTeX project (⌥⌘N). Click once to select a file. Double-click or press Return to open it. ⌘W saves and returns to the file list. ⌘O switches between the selected file and the list.
- Use All files, Favorites, Documents, LaTeX, Manuscripts or Trash. Sort using the column names and filter by date. In a narrow window the navigation button opens the same destinations.
- Choose New Folder (⇧⌘N), or right-click empty space in the file list. Double-click a folder row to open it. Click a breadcrumb or press ⌘↑ to go up. Drag files or a folder onto a folder row, sidebar folder or breadcrumb. Right-click a folder to rename, move or delete it when empty.
- Use ⌘Z to undo and ⇧⌘Z to redo. The library remembers organization changes such as pins, folder moves, renames and trashing files during the session. Undoing file creation puts the file in Trash so any writing stays recoverable. Permanent deletion and emptying Trash clear library undo history. Editor actions use that editor’s undo history.
- Press ⌘F and type to preview up to five matches without changing the file list. Return shows all results. To open one directly, use ↑ or ↓ and Return. Escape backs out of search. Search respects the current section and filters. BM25F ranks titles and body text, including the main source of LaTeX projects. Put a phrase in double quotes to match it exactly.
- Click the centered name in any editor once to rename the file. The window title follows the file name and returns to “breathless” in the library. Return finishes editing and Escape cancels. The file menu, right-click menu and … button also offer duplication, export, dates and Trash. Restore files from Trash or confirm permanent deletion.
- Import (⇧⌘O) or drag a file into the library to work on a local copy. A Scrivener package opens as a linked Manuscript. Other folders and ZIP archives open as LaTeX projects. Export creates a separate file.
- Open breathless → Settings (⌘,) to change the interface text size, choose whether to reopen your last workspace, and see how much disk space the library uses.

### Workspace and navigation

Press ⌃⌘J for the quick switcher. Space previews a file in the library. Choose a read-only reference from the switcher to keep a second file on screen. Press and hold Back or Forward to see recent locations. Drag the title folder to Finder to export rich text, a manuscript project or the main TeX source. Hold Option for plain text or a current compiled PDF. Use File → Review before exporting to inspect the formats first, or File → Export project folder for the complete LaTeX project.

Opening a file restores its selection, reading position and panel settings automatically. A Manuscript also remembers the active scene. LaTeX remembers the active source, each visited source’s position and the PDF view. Breathless checks for changes every 15 seconds and saves positions on navigation and when the app loses focus.

View → Workspace lets you save a layout for each editor and display size, opt in to restoring the last workspace, configure shortcuts, read aloud and mask drafts when switching apps. F6 and ⇧F6 move between panes. In Documents and LaTeX, ⌃⌥⌘F enters Focus. Move to the top edge for controls or press Escape to restore the layout.

Pause over a formatting tool for a before-and-after example. Use the double chevron to reach displaced commands in a narrow window. Submenus open alongside their parent where space permits. Move diagonally into the submenu or use the arrow keys. In a narrow window use the Back row to return.

View → Workspace → Patterned review marks adds non-color cues to manuscript labels and review marks. Reduce background work on battery or in Low Power Mode limits live previews to titles and skips uncached covers. Press Return for full search results.

View → Workspace → Writing session starts a local timer (⌃⌥⌘T). Extend it by five minutes (⌃⌥⌘E), hide progress or choose a break. Session counts stay in memory unless you save the summary. In Accessibility & sounds, keep controls visible, choose a hover delay, inspect control order, try the reading lens or open a read-only proof. In that proof, use H for headings, N for notes, T for tables and F for figures.

## Comments and suggestions in all three editors

Turn on Edit → Suggesting or click Suggest edits in the comments panel. Type, replace or delete text. Additions appear inline and deletions appear struck through. Select a suggestion in the text or panel to accept or reject it. Use ⌘Z and ⇧⌘Z for these decisions, replies, resolving threads and other review actions. Click Stop to return to ordinary editing.

Suggestions track text changes only. Formatting and embedded objects are edited directly. Proposed text is part of the working draft and will appear in LaTeX builds and exports. Review pending suggestions before sending a copy.

Select a passage and press ⌥⌘M. Type a comment and press ⌘Return to post. Click the speech bubble in the window bar or press ⌥⇧⌘A to toggle the panel. Click a highlighted phrase to open its thread, or click a thread to return to its passage. Use the arrows to move between matches, the search field to find text in quotes and replies, and the filter to switch between Open, Resolved, All, Tasks and Unlinked.

Choose Queue in the comments filter for open threads in reading order, Suggestions for pending edits, or Today, Overdue and Later for tasks. Use Review report for a summary. Choose Review edit in a tracked change’s menu to compare the original, proposal and text that would be kept, then accept or reject it. Compare passages preserves the proposal even after rejection. Use the thread menu to suggest replacement text, link another selection, compare passages and assign a due date. View → Workspace → Review outline (⌃⇧⌘M) combines comments and edits with available compiler diagnostics. Draft replies resume when you return. Use Cancel to discard one.

Use Reply to continue a thread and the checkmark to resolve it. The … menu lets you edit, react, copy, mark a task, reopen or delete. If you remove a passage, the thread remains available under Unlinked. Select a new passage, then choose … → Attach to selection. Older local document annotations are imported as comments.

Comments are stored with the local draft and its version history. They follow manuscript scenes, LaTeX source files and running headers or footers. They are separate from TeX line comments (⌘/), printed pages and exported source code. A full manuscript backup includes its review data. These are single-user threads without accounts, notifications or online sharing.

In the comments filter, choose Review rounds to import highlights from a searchable PDF, exchange comments using a local JSON file, group discussions, print a worksheet, prepare reader questions or sign off a section. Imported quotations match across project files and scenes. Check Unlinked if the passage is repeated. Review files contain quotations, decisions and messages. Review the contents before sharing.

## Documents

Under Edit → Writing → Revise, expand or shrink selections, join prose, move paragraphs, keep a drawer of cut passages, preview recent edits and queue replacements to undo together. Cut storage is optional and travels inside the private document. Under Language checks, compare vocabulary, review repetitions or choose English and French passage-language overrides. Language suggestions require human review.

View → Customize Toolbar saves group layouts or individual tool positions. Turn on Arrange Individual Tools, choose a tool and move it or give it priority when space is limited. Restore Defaults resets both arrangements. In the editor, pinch or use Command-scroll to zoom around the text beneath the pointer.

New documents start on US Letter with 11 pt text. Choose View → Page Layout to switch between Letter, Legal, A4, A5 and Pageless. The layout is saved with the document. Pageless text reflows within a centered column and prints on Letter. At 100% zoom, the editor displays each point at 1.5 screen points for readability. Narrow windows fit the paper to the available width until you set a zoom level. Display scaling leaves printed sizes and existing text formatting intact.

File names and dates stay outside the body. The single toolbar adapts to the window width. Use the double chevron for overflow, ⌥⌘R to hide or show the toolbar and ⌥/ to search the menus. Press ⌘/ to open a searchable keyboard guide. Interface typography uses regular weight. Bold is available as an explicit text format.

- Select text or pick a font and size before typing. The font list supports type-ahead. Type an exact size in points and press Return.
- Use the down chevron to restore the toolbar, or choose View → Show Toolbar.
- Hover over either slim ruler to bring its ticks and handles into focus. Drag the boundary between the shaded and white areas of either inch ruler to change page margins. Drag the blue markers on the top ruler to adjust first-line, left and right indents. Click to add a tab stop, right-click to choose left, center, right or decimal alignment, and drag a stop off the ruler to remove it. The View menu toggles rulers, nonprinting characters, outline, bookmarks and comments.
- Start a paragraph with `1.`, `*` or `[]` followed by a space. Tab nests selected list items and ⇧Tab moves them back. Return continues or splits an item. ⇧Return adds a line within it. Return on an empty item moves up one level or ends the list. Format → Bullets & Numbering changes markers and numbering.
- View → Show Word Count adds a panel below the document. Click it to count words, characters, characters without spaces or paragraphs. Select text to count just that selection. Automatic list markers and embedded objects are excluded.
- Insert pictures, tables, links, comments, special characters, dates, code blocks and breaks. Click a picture once for resize handles and text wrapping. Drag a corner to resize proportionally. Double-click a raster image or choose Crop Image to crop it. Right-click to rotate it, crop by percentage or reset crop and rotation. Undo treats a drag as one edit. The table menu adds or removes rows and columns in ordinary tables. Tab and ⇧Tab move between cells. Tab in the last cell adds a row. Select a cell, row or table to change fill, borders, padding or alignment. Structural editing is disabled for complex merged or nested tables.
- In a document or manuscript scene, ⌘F highlights matches as you type. Choose case, whole-word and accent options, expand Replace for substitutions, or undo Replace All in one step. Both editors also support spacing before and after paragraphs.
- Insert → Equation opens a LaTeX math field with a preview. Enter a formula such as `\frac{a}{b}` without dollar signs. The result is a resizable vector PDF. Double-click it to edit the stored formula. This tool uses pdfLaTeX with amsmath and amssymb.
- Apply heading styles, then choose Insert → Table of Contents. Follow a generated link to navigate. Right-click a generated line to refresh the list after headings change.
- Open DOCX, RTF, RTFD, Markdown and plain text. Export DOCX, RTF, RTFD with pictures, PDF, Markdown or plain text. DOCX conversions use AppKit and can lose complex layout or unsupported fields. Choose formatted Markdown to convert common headings, lists, emphasis and links, or open the original markup. A single Document Markdown export puts embedded images in a companion assets folder with relative links. Keep that folder beside the Markdown file. Local comments, bookmarks and editable equation sources are kept in the library.
- The macOS menu bar follows the active view. In-window menus use custom glass surfaces with a translucent fallback on older macOS versions. Open a menu, then hover over a neighboring menu to switch. You can also use arrows, Return and Escape. The system owns the window controls, file chooser and print dialog. The typing caret stays solid while typing and pulses after a pause. Reduce Motion disables animation.

| Common command | Shortcut |
| --- | --- |
| Cut, copy, paste, select all | ⌘X, ⌘C, ⌘V, ⌘A |
| Paste and match style, paste special | ⇧⌘V, ⌃⌘V |
| Copy and paste formatting | ⌥⌘C, ⌥⌘V |
| Undo, redo | ⌘Z, ⇧⌘Z or ⌘Y |
| Bold, italic, underline, strikethrough | ⌘B, ⌘I, ⌘U, ⇧⌘X |
| Link, comment | ⌘K, ⌥⌘M |
| Decrease or increase size by one point | ⌘[, ⌘] |
| Headings, normal text | ⌥⌘1 through ⌥⌘3, ⇧⌘N |
| Left, center, right, justify | ⌘L, ⌘E, ⌘R, ⌘J |
| Find, replace, next match | ⌘F, ⌃H, ⌘G |
| Zoom in, out, reset | ⌘+, ⌘−, ⌘0 |
| Full screen | ⌃⌘F |

### Print layouts

Select paragraphs and choose Page Layout → Section Layout for Print & PDF. Set landscape orientation, choose one to three columns, and set a gap in points or drag the shaded gap on the ruler. Preview Print Layout shows the result. A change of geometry starts a fresh sheet. The editing canvas and its generated contents page numbers still follow the base paper geometry. Linked notes print together at the end. Rich-text and word-processing conversions may omit these print settings.

### Headers, footers and page numbers

- In a paged layout, double-click the top or bottom margin, or use Insert → Page Elements → Header or Footer. Format the text with the normal toolbar. Click the body, choose Done or press Escape to return to the draft.
- Choose Different First Page to create a separate cover, or Different Odd and Even Pages for facing pages. Adjust the distances from the edges under Format → Headers & Footers. A Section Break (Next Page) creates a new section. Turn off Link to Previous in that section to give it independent running text.
- Open Insert → Page Elements → Page Numbers. Choose a placement, insert a field at the cursor, add a page count, or choose Page X of Y. More Options lets you set alignment, number style, starting number, first-page visibility and section behavior. Hidden page numbers still count.
- Page number changes with each page. Total Number of Pages repeats the document length. To fix an older header or footer that repeats the same number, double-click it and choose Page number. If the number appears within other text, select just the number first.
- Pageless mode hides running elements. Return to a paper layout to see them again. Use PDF or Print for rendered pages and breathless or RTFD for editable page settings. Other apps may ignore the extra RTFD metadata. DOCX, RTF and plain text exports omit the running elements. Keep headers and footers below half the available page height to avoid clipping.

## Manuscripts

1. Open New → Manuscript. Add scenes and folders with +. Use the binder to organize chapters, character sheets, places, notes and research. Drag sections to move them. Right-click a folder and choose Edit Together to write across its scenes while preserving their boundaries.
2. Press ⌘1 for the editor, ⌘2 for the corkboard or ⌘3 for the outliner. Rearrange cards to change the draft order. View → Corkboard Layout also offers freeform positioning and grouping by label. Narrow editor columns reflow the text while retaining the saved page layout.
3. Use the inspector to record a synopsis, notes, status, labels, keywords, collections, custom metadata and footnotes. Search the binder with ⇧⌘F. Save a search as a collection or enter comma-separated collection names in Metadata.
4. Take snapshots of a scene before rewriting it. Compare or restore a snapshot from the inspector. View → Open Alongside opens up to three read-only references beside the editable draft. Import images, saved web text, PDFs, audio and video as research. Use View → Composition Mode to focus on the writing and Esc to return.
5. Set project, section or session targets in Project → Writing Targets. The Project menu also provides templates, screenwriting paragraph formats and project compilation. Compile follows binder order and honors section exclusions. Available formats include PDF, DOCX, RTF, ODT, EPUB, Markdown, text, LaTeX and Final Draft XML. Some formats place footnotes at the end of a section. Screenplay export infers elements from the text.
6. Use Project → Back Up Manuscript for a portable `.manuscript` file. Import it from the library to restore a separate project. Project → Back Up on Close optionally retains five distinct backups per project in `~/Library/Application Support/breathless/Backups`. This requires a volume with extended attributes. Keep an independent backup on a separate disk. Cloud sync is unavailable.

Find in Project (⇧⌘F) lists individual text matches with their section and context. Click one to select the passage, or use ⌥⌘G and ⌥⇧⌘G to step through results. Project → Review Scene Notes brings all Inspector notes together with links to their sections. View offers Reveal Section in Binder (⌥⌘B) and Focus Binder on This Folder. Each scene retains its selection and scroll position when you move around or reopen the project.

See the [Manuscript workflow research](MANUSCRIPT-RESEARCH.md) for user feedback, the workflow comparison, and outstanding compatibility gaps.

### Scrivener 3 projects

1. Close the project in Scrivener and make sure all files are available locally. For your first exchange, use a copy. In the library choose File → Import… (⇧⌘O), drag in the whole `.scriv` package, or use Finder → Open With → breathless. The inner `.scrivx` also works when inside its original `.scriv` folder.
2. Edit the manuscript. Autosave and version history belong to your local breathless draft. Open that draft from the library to continue. Importing the package again creates another draft.
3. Press ⌘S or click Save to .scriv, then choose Update Project. Breathless checks the staged files and binder before replacing the project and leaves a dated backup beside it. Reopen the updated original in Scrivener. If the project changed elsewhere, use Export Copy… or reopen the latest project. There is no live merge.
4. File → Export Scrivener Project… (⇧⌘S) creates a separate package under an unused name. This works with new Manuscripts too. Exporting, duplicating a draft or restoring a portable backup does not give that copy permission to overwrite the original.

The importer stores a compressed copy of the whole package. It preserves untouched file contents, binder identifiers, unknown XML, research and compile settings. Supported edits include scene text and common formatting, reordering, synopses, notes, labels, status, inclusion in compile, keywords, ordinary collections, existing text metadata and scene snapshots. Edits that would disturb protected formatting or annotations can be refused. You can keep editing and back up the local draft. Proprietary annotations, complex formatting and unusual project extensions may be preserved only in the source files. Some breathless-only fields use a settings file that Scrivener does not display. Verify the exported copy in Scrivener before relying on it.

Projects must use the Scrivener 3 UUID-based format. Limits are 256 MiB of regular files, 30,000 files and 32 binder levels. Locked projects and symbolic links are rejected. Always close one app before updating the project with the other.

## LaTeX projects

Choose New → LaTeX project for a starter article. Import a single `.tex` or `.ltx` file for standalone source. For references, figures, custom classes and other dependencies, import the containing folder or ZIP. Use the file tree to add, upload, duplicate, rename or move files. A file path such as `sections/methods.tex` creates its parent folders.

Open a file from the tree to add a source tab. Switch tabs with ⌃Tab or ⌃⇧Tab and close the current tab with ⌥⌘W. Tabs restore the caret and scroll position for each file. The open tabs come back when you reopen the project.

Opening an editable project compiles it once. Selecting a project in the library does not run TeX. Choose the main file and engine under Compiler. Enable Auto compile for further builds as you edit, press ⌘Return to compile, or ⌘S to save and compile. If a build fails, the editor opens the log and displays the first error. Jump to the file and line when the compiler reports a location. For a recognized incomplete command declaration, the log points back to the declaration and offers Fix & compile. This applies one undoable edit after checking that the source still matches the diagnostic.

Recompiling keeps your current source position, PDF zoom and location within the preview, including when you scroll during a build. If the output gets shorter, the preview stops at the nearest remaining page. A failed compilation retains the last successful view for the next successful build.

Click the PDF zoom percentage between − and +, enter a value from 10% to 1000%, and press Return. Manual zoom stays fixed during source jumps and changes to the comments pane. The fit button scales the PDF to the available preview width.

Type `\begin` to choose an environment and insert its opening and closing lines together. Suggestions also find commands, labels, citation keys and paths in the project. Use the arrow keys to choose, Tab or Return to accept, and Escape to dismiss. Ctrl-Space opens suggestions on demand. Typing a math or group delimiter inserts its partner, and typing over the partner moves the caret past it. View has switches for both typing aids.

Source colors distinguish commands, environments, reference keys, file paths, math, comments, verbatim text, and BibTeX fields. Click a marker beside a line or the diagnostics button in the source status bar to jump to an issue. Live checks flag unbalanced braces, math delimiters, and environments without running TeX. Compiler errors and located warnings are identified separately. For macros or environments that cross file boundaries, use Layout → Check This File While Typing to turn off live checks for that file.

The editor can show adjustable source text (12.5 pt by default), PDF or both with a draggable divider. Each file keeps its own undo stack while open. Project changes such as setting the main file, switching compilers, importing and deleting files can also be undone. A rename that switches between binary and text formats is outside undo history. Undoing an import preserves files that have since changed. Return continues indentation and list items. ⇧Return inserts a plain newline. Search supports live matches, case and whole-word filters, replacement and up to 500 project hits. PDF tools include page navigation, search and statistics. Right-click selected text to search for it in the other pane. Double-click a word in source to reveal the corresponding PDF passage or press ⇧⌘J at the caret. Double-click the PDF to open its source, including a referenced file. Click a File outline heading once to move both panes. Navigation uses the bundled SyncTeX executable and the map from the same build as the PDF. If source has changed, forward navigation requests a fresh build. A reverse jump can still follow a uniquely identifiable line. Otherwise, recompile and retry. Generated text, macros and whitespace can map to a line or have no corresponding source.

File → Export project ZIP saves all source files and assets. Export project folder creates a named folder inside the destination, adding a number if the name is taken. Export PDF compiles any pending changes before opening the save dialog. When compilation fails, check the highlighted error. If an older PDF is available you can explicitly export that build. File → Review before exporting is optional and lists the affected sources and lines.

| LaTeX command | Shortcut |
| --- | --- |
| Follow a reference, citation, input or definition | ⌘J or ⌘-click |
| Go back or forward | ⌘[ or ⌘] |
| Toggle line comments | ⌘/ |
| Complete a command, reference or citation | ⌃Space |
| Find and replace in the file | ⌘F |
| Search project | ⇧⌘F |
| Go to line | ⇧⌘L |
| Delete line | ⌘D |
| Indent or outdent selection | Tab or ⇧Tab |
| Print compiled PDF | ⌘P |

### Source and preview tools

Project → Source tools includes a definition preview, reference renaming with review, snippets, BibTeX author rows, indentation, folding, project structure and spelling tools. Use ⌥⌘[ to fold and ⌥⌘] to expand. The compiler menu includes build profiles, automatic build timing, chapter builds, grouped warnings and a build summary. Use preview tools for page thumbnails, exact zoom, a separate preview or a comparison with the preceding successful build. The blue thumbnail outline follows the viewport. Choose Layout → Customize Toolbar to move or prioritize source editing buttons, and Layout → Set pane sizes for numeric widths.

Project → Structure & input provides paired environment edits, section moves, extraction and inlining, source encoding, document class settings, a command index and aligned table previews. Compiler → Diagnostics & reproducibility inspects dependencies, pass changes, bibliography keys, labels, PDF resources, timing, limits and package isolation. The reproduction kit includes the project and the recorded TeX Live files it can collect. Check its external input list for system fonts and separately installed packages. Check redistribution rights before sending a kit.

### Built-in compiler

The app includes pdfLaTeX, XeLaTeX, LuaLaTeX, latexmk, BibTeX, Biber, MakeIndex, packages and fonts in `Contents/Resources/texlive`. Document equations use the same runtime. No separate TeX installation or companion folder is required. The first line of the compiler log identifies the engine and shows “Built-in TeX Live” when using the embedded runtime.

### Preparing TeX for a build

The build uses `target/texlive` as a staging directory. A clean build prepares it automatically. To stage it in advance with internet access, run the setup script once.

```sh
./scripts/setup-tex.sh
```

The script verifies an official BasicTeX installer, extracts it into the project and adds the packages listed in `scripts/tex-packages.txt`, including the CM-Super outlines used by TS1 bullets. It also accepts a downloaded BasicTeX package as its first argument. Set `BREATHLESS_TEX_REPO` to use a compatible TeX Live repository. For development, `BREATHLESS_TEX_BIN` explicitly overrides the compiler with an absolute binary directory.

Add packages to the staging directory by TeX Live package name and rebuild to include them in the signed app. Editing a signed app directly invalidates its signature.

```sh
./scripts/add-tex-packages.sh cm-super
./scripts/bundle.sh --offline
```

For TeX Live’s full scheme, run `./scripts/add-tex-packages.sh --full`. This downloads several gigabytes. A matching TeX Live repository is required. Teams can also include project-specific `.sty`, `.cls`, `.bst`, fonts and assets in the source folder or ZIP.

Automatic engine selection recognizes common TeX program directives and font packages. pdfLaTeX, XeLaTeX and LuaLaTeX run locally. The compiler uses latexmk where available and otherwise runs multiple passes with bibliography and index tools as needed. TeX builds use an isolated temporary directory and cannot download packages, execute custom latexmk configuration or enable shell escape. Packages that invoke external tools can require pre-generated output. The installed engines, fonts, package versions and project dependencies affect compatibility with Overleaf. The editor does not implement Overleaf’s visual editing or cloud collaboration.

Imports allow up to 10,000 files and 256 MiB of project data. Builds have a 180-second limit, a 2 MiB log limit and a 256 MiB PDF limit. Unsupported project archives open in read-only recovery mode.

## Local data and version history

Files autosave locally. Click the clock or press ⌥⇧⌘H to preview and restore an earlier draft. Restoring retains the displaced draft. LaTeX history previews the main source and restores the project’s supporting files as well. Restoring a Manuscript version restores its binder and supporting material together. Nearby autosaves share a two-minute checkpoint. Explicit saves and navigation start a new checkpoint on the next edit. Unpinned revisions normally rotate after 30 versions or 32 MiB. Named milestones are retained outside normal rotation. Use history options to compare drafts, recover an excerpt or open a separate copy. In a writable editor, choose Restore one source file to recover a changed or deleted TeX file, or Recover one scene to append a copy of a historical scene to the draft. The recovered scene has a new identity and no Scrivener link. Hover over the save indicator to check the last verified library write, destination and pending changes.

The unencrypted library lives at `~/Library/Application Support/breathless/journal.json`. Use File → Library to create and verify a portable backup, configure scheduled backups, or review storage and recovery options. The optional login prompt gates app launch. Anyone with file access can still read the journal and its backups. Back up the library before upgrading. Older library data upgrades to format 7 on the next write. Older releases cannot open the upgraded library. For development, set `BREATHLESS_DATA_DIR` to a separate directory.

## Feature coverage

Build 10 simplifies the library around folders. Saved searches and library tags have been removed from the interface and search results. Existing archives retain their original metadata. Optional export checks are grouped under File → Review before exporting. The indexes below describe earlier builds.

[Build 9 features and verification](RELEASE9.md) covers the 24 previously partial workflows and all [240 additional requests](NEXT.md), including remaining limitations and interactions that still require manual checks. [The original index](FEATURES.md) covers the earlier 200 suggestions.

## Verification

These checks use test fixtures and temporary files. Run `./scripts/test-documents.sh` from a macOS shell for the document regression suite. It exercises typing and shortcuts, rich text and line layout, lists, tables, images, rulers and margins, pagination and running elements, comments and suggestions, restoring a workspace, publication formats, equations, and Finder actions through the Rust storage bridge.

Run the library bridge and compiler suites from a normal macOS shell so AppKit can present sheets and macOS can apply the compiler sandbox. The bundled check verifies a relocated copy of the app, then runs the compiler suite in that copy with no adjacent TeX tree or environment override.

```sh
cargo test --locked --target aarch64-apple-darwin
./scripts/test-editor.sh
./scripts/test-rulers.sh
./scripts/test-workspace.sh
./scripts/test-browser.sh
./scripts/test-library-bridge.sh
./scripts/test-manuscript.sh
./scripts/test-inspector.sh
./scripts/test-planning.sh
BREATHLESS_TEST_MEDIA=1 ./scripts/test-material.sh
./scripts/test-publish.sh
./scripts/test-backups.sh
./scripts/test-scrivrtf.sh
./scripts/test-scrivener.sh
./scripts/test-latex.sh
BREATHLESS_TEST_COMPILE=1 ./scripts/test-latex.sh
./scripts/test-texcompiler.sh
./scripts/test-texcompiler.sh --bundled
./scripts/test-equation.sh
```

The library bridge test uses a separate data directory and checks native actions through the Rust persistence layer, including opening the New Folder sheet from a folder’s context menu. Run `BREATHLESS_TEST_COMPILE=1 BREATHLESS_TEST_SAVE_PANEL=1 ./scripts/test-latex.sh` to also drive the real macOS save sheet for a temporary ZIP. The suite compares the archive and folder with the original sources and reads the text of the recompiled PDF.

Run `BREATHLESS_TEST_PDF=1 ./scripts/test-workspace.sh` from a normal macOS shell to test PDFKit resizing while the comments pane opens and closes.

For an optional live macOS window check, run `BREATHLESS_TEST_SPACE=1 ./scripts/test-workspace.sh` while logged in and unlocked. This opens a temporary Manuscript, enters and leaves a full-screen Space, checks the title bar’s visibility and hit targets, then exits. To capture each state, point `BREATHLESS_PREVIEWS` at an existing output directory. Run the ordinary workspace suite separately. The optional `python3 tests/private-library.py` check creates, mounts and removes a disposable encrypted disk image.

Pass one or more paths to closed `.scriv` packages to `./scripts/test-scrivener.sh` for additional round-trip checks. The suite edits disposable copies under `target`, verifies untouched files and backups byte for byte and reopens the output using the breathless reader. It does not launch Scrivener. The [sample project](https://github.com/writerslogic/scrivener-mcp/tree/main/tests/sample-project.scriv) and [Welcome project](https://github.com/writerslogic/scrivener-mcp/tree/main/assets/sample-project/Welcome.scriv) are examples.
