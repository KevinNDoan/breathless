# 240 more ideas for breathless

This list preserves the original requests and continues the numbering of [the first 200 ideas](POLISH.md). The [build 9 report](RELEASE9.md) lists the implementation, limits and test evidence for each item.

For a first round, try **215** for finding a half-remembered passage, **240** for recovering a cut paragraph, **310** for keeping references accurate, **351** for checking a novel’s continuity and **407** for reproducing a TeX build.

## Library upkeep

201. Add a file inbox for unsorted imports. Moving a file to a folder clears its inbox flag.
202. Support aliases in several folders. Editing an alias updates the single original and deleting an alias removes only the shortcut.
203. Let a folder supply default tags for newly created files. Preview those tags before applying them to older files.
204. Add a batch renamer that previews sequence numbers, dates and replacements with collision checks.
205. Group files by project, creation month or last edit week. Let each group collapse independently.
206. Offer a calendar view with a small mark for each day a draft changed. Select a day to inspect its files.
207. Let a writer set aside a finished project in a read-only archive with an explicit command to resume editing.
208. Add a file information panel with the original import format, import date, last export location and editable description.
209. Let writers attach a short private note to a folder. Keep it visible just above the file list while browsing that folder.
210. Allow custom sort orders inside individual folders. Retain the order when switching between list and grid.
211. Show a folder’s recursive size and document count before a bulk move. Include a separate count for aliases.
212. Let the Trash group files by deletion event so a whole accidental cleanup can be reviewed and restored later.

## Finding a passage

213. Support a negative search term that excludes files containing a word or phrase. Show excluded terms separately.
214. Let a search require any of several phrases. Highlight which alternative matched in each excerpt.
215. Offer proximity search for two words within a chosen number of sentences, even when their order is uncertain.
216. Add a visual query builder that combines nested groups of conditions and shows a live result count at every level.
217. Search for ranges of dates using a calendar with inclusive start and end days.
218. Offer an explicit search scope for image descriptions, figure captions and embedded file names.
219. Group results by matching heading. Expand a heading to see its matching paragraphs in reading order.
220. Let users search one project’s excluded material without bringing it back into the published draft.
221. Show a map of recurring phrases across a long work, with one bar per chapter and links to every occurrence.
222. Add a concordance view that lines up occurrences of a word in the center of the window with context on both sides.
223. Offer a search limited to passages that changed since a chosen date, with links back to the earlier wording.
224. Enable a separate recent-query list for each library with controls to remove one query or disable retention.

## From an idea to a draft

225. Provide a keyboard-accessible capture window that appends a thought to a chosen inbox file without changing the active editor.
226. Allow a selected paragraph to become the seed of a new file. Leave an optional link to it in the original.
227. Offer a branching outline for early planning. Promoting a branch to a draft creates headings and empty paragraphs.
228. Let authors prepare a queue of writing prompts and draw one without repeating earlier prompts.
229. Add a scratch sheet that stays beside the document, saves with it and can be cleared independently of the body.
230. Let the New menu create a dated series with a configurable week start and a rule for weekends.
231. Provide a local template gallery with previews, example text and a command to reset just one customized template.
232. Make template fields ask for values once when creating a draft, then fill repeated occurrences throughout the file.
233. Offer a writing brief with audience, purpose and maximum length visible while outlining.
234. Allow a folder of source notes to become a draft in a chosen order. Preserve links to the contributing notes.
235. Add a daily reflection view that can bring up a passage written on the same date in a previous year.
236. Let writers draft alternate openings and endings side by side, then promote one while keeping the others outside the body.

## Revision and editing

237. Select a sentence, paragraph or complete quoted phrase with successive presses of an expand-selection command.
238. Add a shrink-selection command that walks back through the exact boundaries chosen during expansion.
239. Offer a command to join hard-wrapped prose while preserving lists, verse, code and intentional paragraph breaks.
240. Keep a document-specific drawer of intentionally cut passages with the previous and next sentence for context. Restoring one leaves the clipboard untouched.
241. Add paragraph transposition that swaps the two paragraphs around the caret and keeps the caret on the same word.
242. Let writers split a sentence at the caret and inspect capitalization and punctuation before applying both changes.
243. Support selecting a rectangular block of text in monospaced passages for aligning examples and editing fixed-width data.
244. Offer reversible changes between straight, curly and language-specific quotation marks across one selection.
245. Allow a paragraph to be locked during revision. Show a small lock at the margin and ask before editing its contents.
246. Add a shortcut to wrap the current selection in a chosen pair of quotation marks, brackets or parentheses.
247. Show successive edits as named steps in an Undo history. Preview the document at a step before returning to it.
248. Let an edit session collect selected changes into one undoable operation even when the passages are far apart.

## Language and proofreading

249. Identify nearby repeated words, with separate thresholds for common words and proper names.
250. Mark likely missing closing quotation marks across paragraphs while allowing dialogue that continues on the next line.
251. List inconsistent treatments of compound words, including open, closed and hyphenated variants.
252. Compare American and British spelling in one document. Let writers mark intentional exceptions for individual speakers.
253. Identify acronyms used before their first definition. Offer a link to the first expansion found later in the text.
254. Check that numbers and their units follow a selected spacing convention. Exclude calculations and source examples.
255. Add a report for inconsistent numerical ranges, minus signs, en dashes and date spans.
256. Let the editor inspect leading and trailing whitespace around punctuation according to the passage language.
257. Offer a homophone review list with surrounding sentences. Require a decision for each proposed substitution.
258. Highlight abrupt changes in sentence length with a distribution chart and links to the longest sentences.
259. Show reading level estimates by section and disclose the language and formula used for each score.
260. Let authors compare the vocabulary of two selected chapters with ranked lists of distinctive words.

## Type and multilingual writing

261. Provide a glyph browser that shows every available character in the current font, searchable by Unicode name or code point.
262. Identify the actual fallback font that supplies each missing glyph and let users inspect the fallback in context.
263. Add a control for variable font axes such as width and slant with named combinations saved for the project.
264. Support hanging punctuation at the edges of selected paragraphs, with a guide showing the optical alignment.
265. Offer an adjustable first-paragraph drop cap that spans a chosen number of lines and keeps its original text editable.
266. Let writers choose a baseline grid for a section and show which paragraphs drift away from it.
267. Add per-word hyphenation exceptions and a preview of all discretionary breaks before printing.
268. Support ruby text above or beside a character, with separate pronunciation and translation fields.
269. Provide parallel columns for source text and translation. Link the paragraphs so either side can grow without losing alignment.
270. Add a paragraph direction control independent of text alignment and keyboard layout.
271. Display directional isolation marks around mixed-language phrases when editing punctuation at a script boundary.
272. Let a document switch between horizontal and vertical typesetting for supported scripts, with proper punctuation orientation.

## Paper and page furniture

273. Add section-specific watermarks for working proofs with controls for opacity, angle and exclusion from final output.
274. Show editable crop and bleed guides for print layouts and flag objects that stop short of the bleed edge.
275. Allow page backgrounds and edge borders with separate print and screen settings.
276. Offer a reusable title-page designer with editable author, subtitle, edition and imprint blocks.
277. Add an option to begin a chapter on the next odd page and label any inserted blank page in the navigator.
278. Support marginal line numbers with a configurable restart interval and the option to skip blank lines.
279. Add endnotes that can be grouped at the end of a chapter or the whole work, with bidirectional reference links.
280. Let an author change footnotes to endnotes and back while preserving multiple references to the same note.
281. Add a miniature layout proof that highlights unusually empty pages and large blank gaps between paragraphs.
282. Allow a text box to continue in another linked box on a later page. Mark overflow when the chain ends.
283. Offer balanced final columns for newsletters and a visible switch to keep the last column short.
284. Preview the effect of a binding or trim change on total page count before applying it.

## Forms, lists and data

285. Add reusable form fields for names, dates, short text and checkboxes. Tab through the fields in a defined order.
286. Support protected forms that let a reader fill in responses without changing instructions or surrounding layout.
287. Let a table cell calculate a sum, average or percentage and show which cells contribute to the result.
288. Add a recalculation warning when deleting a row would invalidate a formula reference.
289. Allow decimal alignment by column and choose the decimal character independently of the Mac locale.
290. Show cell-level validation rules for numeric ranges and required values. List invalid cells before export.
291. Add a table transposition command that previews column headings becoming row labels.
292. Offer a small native chart linked to selected table cells, with an editable axis title and data labels.
293. Generate mailing labels from a local CSV file. Preview each merged record and skip incomplete addresses.
294. Support list numbering tied to the surrounding chapter, including legal numbering such as 3.2.1.
295. Let a checklist item carry a completion date and offer a view of items completed during a chosen week.
296. Add a command to sort an ordinary list alphabetically while keeping each item’s nested children together.

## Visual material

297. Add an image contact sheet showing each original file name, rendered size, color profile and page of use.
298. Detect identical image bytes across a project and offer to consolidate the originals while preserving independent crops.
299. Provide a scan cleanup tool with deskew, background whitening and a split preview of the original image.
300. Create simple vector diagrams with connected boxes, arrows and editable labels that follow shapes when moved.
301. Add an annotation layer over an illustration with numbered callouts and a separate editable legend.
302. Let an image use a local linked original. Show a prompt to refresh or embed the last known version when it moves.
303. Offer a grayscale proof of a figure and identify legend colors that become indistinguishable in print.
304. Add a scale bar tool for maps and scientific images with units and a calibration step.
305. Support side-by-side figure panels with shared captions and automatically generated panel letters.
306. Let users choose how a transparent illustration looks against paper by previewing it on multiple backgrounds.
307. Add a command to extract all embedded originals with a manifest linking each exported file to its source location.
308. Show the effective printed resolution of a placed image and warn when resizing pushes it below a selected threshold.

## Citations and reference works

309. Import a local CSL style file and preview its output on the bibliography before adopting it.
310. Identify broken internal references before printing and offer likely replacements based on the old destination text.
311. Add a dedicated index editor for marking terms, spelling variants, subentries and cross-references.
312. Generate an alphabetical back-of-book index that merges consecutive page ranges and links back to the marked terms.
313. Create separate lists of abbreviations, illustrations and tables from tagged material in the draft.
314. Allow several editions of a source to share a parent record while retaining distinct page references.
315. Let a quotation carry a source-language original and a translated rendering, with one chosen for publication.
316. Display a quotation alongside its local source and highlight omissions or added words for verification.
317. Add a citation locator for volumes, chapters, verses and timestamps alongside ordinary page references.
318. Import RIS and EndNote XML into a local bibliography. Preview the records that would merge with existing sources.
319. Read embedded metadata from imported research PDFs and ask which fields to use when the title page disagrees.
320. Offer a bibliography check for missing publication details, duplicated identifiers and inconsistent author name order.

## Evidence and research

321. Preserve a local capture of an imported web article with its source address and retrieval date. Keep links inert until activated.
322. Let a researcher rotate, reorder and remove scanned pages in a working copy while retaining an untouched original.
323. Offer a research matrix that compares what several sources say about the same claims, with evidence attached to each cell.
324. Add a source reliability note with a visible distinction between primary evidence, commentary and unverified material.
325. Let users tag interview passages by topic and export a selection of quotations with speaker labels and time spans.
326. Generate an audio waveform for local recordings and let users trim playback loops to sentence boundaries.
327. Import and export time-aligned WebVTT transcripts so edits can move between the manuscript and a video editor.
328. Provide a local map for location notes using a user-supplied image, with pins that open the corresponding binder records.
329. Allow a research item to be marked confidential and require an explicit decision before including its quotations in a draft export.
330. Record usage rights for illustrations and excerpts. Show a review list for permissions that expire before publication.
331. Add a local evidence packet export containing selected source pages, their citations and the passages they support.
332. Let research notes attach to several manuscripts through read-only references, with a command to bring a private copy into one project.

## Revision with readers

333. Accept an annotated PDF returned by a reader and map its highlights to passages in the originating draft.
334. Support a local review exchange file that carries only comments, anchors and chosen reviewer initials.
335. Detect a repeated import of the same review exchange and preview which replies or decisions are new.
336. Group review threads by a custom category such as facts, pacing, design or permissions.
337. Let an author record why a recommendation was declined and keep that decision with the resolved thread.
338. Add a command to combine duplicate threads, preserving the original quotations, timestamps and replies.
339. Let a comment contain a link to another discussion so a later decision can cite its context.
340. Offer a proofreader’s printed worksheet with wide note margins and a unique line identifier beside each passage.
341. Allow review passes to own separate mark colors and labels. Toggle one pass without disturbing the others.
342. Add a local queue of questions awaiting a reader’s response. Copy selected questions and surrounding text into a plain-text brief.
343. Let an editor nominate a reference version for a review round and show how many passages have changed since it began.
344. Create a final approval checklist with dated sign-offs stored locally and reset affected checks when approved sections change.

## Long-form structure

345. Add viewpoint fields to scenes and a chart of consecutive chapters told by the same narrator.
346. Track a story’s open questions from their introduction through clues and resolution, with warnings for unresolved promises.
347. Offer a grid of plot threads against chapters where moving a beat previews the changes to related scene links.
348. Let a scene occupy a known duration. Flag overlaps when the same character appears in two places at once.
349. Support custom fictional calendars with named months and eras for stories outside the Gregorian system.
350. Add a family tree with relationship labels, alternative names and a direct link to each character sheet.
351. Record facts a character learns in each scene. Flag earlier dialogue that depends on a later revelation.
352. Let an author compare the opening and closing lines of every chapter in a continuous read-only list.
353. Provide a tension curve with author-assigned values and an overlay for a second narrative thread.
354. Allow a scene to be designated a flashback and show both the narrative sequence and the remembered event date.
355. Offer a scene handoff checklist that records where each character, prop and unresolved decision ends up.
356. Generate a short synopsis draft by joining existing scene summaries in order, with an option to exclude spoilers.

## Screenplays, scripts and poetry

357. Add dual dialogue with independent speakers and a preview of the two columns at a page break.
358. Offer automatic continuation markers for dialogue that runs onto another script page, using the selected screenplay convention.
359. Create a production breakdown grouped by location, day or night, speaking roles, props and special effects.
360. Lock production scene numbers and insert lettered scenes without renumbering later material.
361. Provide colored revision pages for script changes and export only pages affected in a chosen revision round.
362. Add a table-read view that assigns a distinct installed system voice to each speaking role.
363. Estimate dialogue duration from each character’s measured speaking pace, with optional pause marks.
364. Create a cue sheet for stage directions, lighting changes and sound effects with links to each line in the script.
365. Offer a verse editor that distinguishes a deliberate line break from a wrap and aligns continuation lines.
366. Let poets annotate stresses and syllable counts above individual words without adding the marks to ordinary exports.
367. Add a stanza rearrangement view with the first and last line visible while dragging.
368. Support facing-page bilingual poetry with aligned stanza starts and independent typographic settings for each language.

## Scrivener interchange

369. Provide a project identity card with the source application version, project identifier and last successful round trip.
370. Let users inspect unrecognized package members in a read-only file tree with sizes and preservation status.
371. Compare two Scrivener projects by stable binder identifiers to locate scenes that share an origin despite later renames.
372. Add a conversion assistant for older packages that records which original fields require a newer Scrivener format.
373. Offer a selective import that copies only chosen binder branches to a new standalone manuscript without linking the original.
374. Let users inspect a table of custom metadata field types and sample values before mapping them to local fields.
375. Preview how a split or merged scene affects existing links, bookmarks and collections in the external package.
376. Provide a read-only browser for Scrivener compile formats so writers can inspect their original publication settings.
377. Allow a local draft to disconnect from its external package while preserving a plain record of the last successful import.
378. Add a check for case-only filename collisions before moving a package between case-sensitive and case-insensitive volumes.
379. Record a receipt for each save-back with the changed member paths and verified byte counts, omitting scene text.
380. Generate a small compatibility sample containing the formatting features actually used by a project for testing in another installation.

## LaTeX source editing

381. Add a command to wrap selected source in a new environment, preserving indentation and any trailing comments.
382. Rename the matching opening and closing environment names together with a preview of the affected pair.
383. Move a complete section, including subordinate sections and comments, through the outline while preserving references.
384. Extract a selected block into a new included file and offer to replace the block with an input command.
385. Inline a local include as a reversible edit with the previous file path recorded in the undo step.
386. Add syntax-aware selection for an argument, command, group, environment and enclosing section.
387. Show a macro definition with its argument count, optional defaults and links to each use in the current project.
388. Offer a project-wide command index that distinguishes user definitions, package commands and unknown macros.
389. Preview the aligned columns of an array or tabular environment while keeping the source text editable.
390. Add a paste mode that escapes reserved TeX characters in prose while leaving recognized math spans untouched.
391. Let writers select the input encoding of an imported source file and preview unrepresentable characters before saving.
392. Add a visual editor for document class options that keeps custom options and nearby comments in the source.

## TeX diagnostics and reproducibility

393. Show the effective search path for each loaded package and flag a local file that shadows a bundled copy.
394. Add a build dependency list from recorder output with sizes, modification dates and the package or source that requested each file.
395. Track the size of every generated auxiliary file and offer to clear only files the compiler created.
396. Identify unresolved citations by comparing cited keys with every bibliography database included in the build.
397. Show a warning when two labels point to different targets but share a key, with links to both definitions.
398. Let users run a package isolation check on a temporary copy to narrow a compilation failure to a small set of imports.
399. Report the first build pass that changed a reference and explain why a subsequent pass was required.
400. Add a font report for compiled PDFs that distinguishes embedded, subset and externally dependent fonts.
401. Offer a reproducibility comparison that disregards creation timestamps and reports changed text, fonts, images and page geometry.
402. Record successful build times by project and identify which stage accounts for a new slowdown.
403. Let a user set memory, elapsed-time and output-size limits for a build with a clear explanation when a limit is reached.
404. Add a project portability check for absolute paths and unsupported external programs before moving the project to another Mac.

## Publishing and handoff

405. Generate a local submission package containing the manuscript, a cover letter and separately named supporting files.
406. Check a manuscript against a publisher’s word limit, required front matter and allowed file types before creating the package.
407. Export a TeX reproduction kit containing the actual dependencies used, runtime versions and a plain-language build recipe.
408. Add a final copy check that opens the exported file independently and compares its text with the intended draft.
409. Let authors assign a release number and changelog to an export and find that exact copy from the library later.
410. Generate a clean reading edition with a custom title page and unobtrusive chapter navigation for beta readers.
411. Add a PDF accessibility report that checks heading order, document language, title metadata and navigation bookmarks.
412. Offer EPUB checks at several simulated device widths and adjustable reader font sizes to reveal clipped content.
413. Export a local HTML reading edition with keyboard navigation, relative links and a printable stylesheet.
414. Allow a set of exports to share one edition number, with separate output directories for print, ebook and proof copies.
415. Provide a cover spine calculator using final page count, paper thickness and printer allowances.
416. Add a print estimate for ink coverage, color pages and sheets needed, with a breakdown by chapter.

## Focus and accessibility

417. Offer a keyboard-driven writing timer with optional breaks, an unobtrusive end signal and a command to extend the session.
418. Show a quiet session summary of words added, words removed and passages revisited, stored only on request.
419. Let a writer hide all numerical progress indicators for one session while continuing to save the draft normally.
420. Provide an accessibility preview that shows the spoken names and reading order of controls in a customized workspace.
421. Add optional sounds for a completed save, failed build or new search result, with a separate volume control.
422. Let users replace all hover-only actions with persistent buttons for switch control and touch input.
423. Offer a dwell delay for popovers and let keyboard users open the same information with a dedicated command.
424. Provide a high-contrast insertion preview when moving text so the destination is visible even at low magnification.
425. Let a user temporarily enlarge just the sentence under the pointer in a floating reading lens.
426. Support single-key navigation in a read-only proof, with distinct actions for the next heading, note, table or figure.
427. Let users specify pronunciation overrides for names, abbreviations and formulas during local speech playback.
428. Add Braille-friendly announcements for entering a table, changing a list level and crossing a manuscript scene boundary.

## Maintenance and trust

429. Provide a local activity log for file moves, imports, exports and restores with configurable retention and no body text.
430. Run a read-only library health check that identifies missing attachments, unreadable project data and broken internal links.
431. Support a rehearsal of a library upgrade on a temporary copy and estimate the resulting disk usage.
432. Allow a backup to be mounted for browsing without importing its files. Copy out just one chosen attachment.
433. Show which files differ between two library archives and estimate the storage cost of merging unique drafts.
434. Add a recovery drill that restores a random sample of files to a temporary library and reports which editors can open them.
435. Let users choose which folders and metadata fields are eligible for macOS Spotlight indexing, with a one-click removal command.
436. Provide a list of every external folder the app has been allowed to use, with controls to forget individual locations.
437. Add a local data inventory showing which preferences, caches and temporary copies remain after a document is deleted.
438. Offer a storage budget for disposable caches and show how much can be reclaimed without touching source files or versions.
439. Let users export their keyboard, layout and writing preferences independently of their private library.
440. Generate a self-contained troubleshooting example from synthetic text that reproduces the current document’s layout settings without including its contents.
